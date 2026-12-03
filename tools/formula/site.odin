package formula_tool

import "core:encoding/json"
import "core:fmt"
import "core:os"
import "core:path/filepath"
import "core:strings"

SITE_SOURCE :: "site"
SITE_OUTPUT :: "build/site"
SITE_CANONICAL_BASE :: "https://formula.modus.systems"
GITHUB_REPO :: "https://github.com/sachahjkl/formula"

// The logo files that the site shows, from docs/, where the README finds them too.
@(rodata)
SITE_SHARED := [?]string{"docs/logo.svg", "docs/wordmark.svg"}

Page_Heading :: struct {
	level: int,
	id:    string,
	title: string,
}

Site_Crumb :: struct {
	title: string,
	path:  string, // site-root relative path, e.g. "index.html", "ref/index.html"
}

Site_Neighbour :: struct {
	title: string,
	path:  string,
}

Site_Nav_Data :: struct {
	guide_headings: []Page_Heading,
	modules:        []Doc_Module,
}

Site_Page_Spec :: struct {
	path:        string, // site-root relative file path, e.g. "guide/index.html"
	title:       string, // full <title> text
	short_title: string, // crumb / heading short title
	description: string,
	section:     string, // "home", "guide", "ref", "notes"
	is_doc:      bool,
	body:        string,
	outline:     string,
	crumbs:      []Site_Crumb,
	prev:        Site_Neighbour,
	next:        Site_Neighbour,
}

Site_Search_Entry :: struct {
	label:     string,
	name:      string,
	section:   string,
	kind:      string,
	signature: string,
	doc:       string,
	path:      string, // site-root relative link, e.g. "ref/pe.html#Section"
}

// Builds the complete static site into build/site with a unified sticky bar,
// 3-column Modus-style documentation layout for Guide / Reference / Notes,
// compiler-backed syntax highlighting, API reference pages, site-wide search,
// and full internal link + anchor verification.
site :: proc() -> bool {
	compiler_ensure() or_return
	compiler_path := compiler_path_for("clang")

	if os.exists(SITE_OUTPUT) {
		if err := os.remove_all(SITE_OUTPUT); err != nil {
			fmt.eprintfln("formula: cannot clean %s: %v", SITE_OUTPUT, err)
			return false
		}
	}

	// 1. Copy non-HTML static assets from site/ and docs/.
	site_copy_assets(SITE_SOURCE, SITE_OUTPUT) or_return
	for path in SITE_SHARED {
		site_copy_raw(path, fmt.tprintf("%s/%s", SITE_OUTPUT, filepath.base(path))) or_return
	}

	// 2. Collect compiler-backed module docs and build cross-reference index.
	modules := docs_collect_modules(compiler_path) or_return
	idx := docs_build_index(modules)

	// 3. Parse hand-written pages (Home, Guide, Notes, Sources) and extract headings.
	home_src := site_read_source_page("site/index.html", compiler_path, false) or_return
	guide_src := site_read_source_page("site/guide/index.html", compiler_path, true) or_return
	notes_idx_src := site_read_source_page("site/notes/index.html", compiler_path, true) or_return
	speed_src := site_read_source_page("site/notes/speed.html", compiler_path, true) or_return
	bench_src := site_read_source_page("site/notes/benchmarks.html", compiler_path, true) or_return
	arch_src := site_read_source_page("site/notes/architecture.html", compiler_path, true) or_return
	sources_src := site_read_source_page("site/sources.html", compiler_path, true) or_return

	nav := Site_Nav_Data{
		guide_headings = guide_src.headings,
		modules        = modules,
	}

	// Build sequential list of documentation pages for clean Prev/Next neighbours.
	ref_index_body, ref_index_headings := docs_render_ref_index_body(modules)

	first_mod_link := len(modules) > 0 ? Site_Neighbour{title = modules[0].path, path = fmt.tprintf("ref/%s/index.html", modules[0].slug)} : Site_Neighbour{title = "Notes", path = "notes/index.html"}
	last_mod_link := len(modules) > 0 ? Site_Neighbour{title = modules[len(modules) - 1].path, path = fmt.tprintf("ref/%s/index.html", modules[len(modules) - 1].slug)} : Site_Neighbour{title = "Reference", path = "ref/index.html"}

	pages := make([dynamic]Site_Page_Spec)

	// Home (presentation layout).
	append(&pages, Site_Page_Spec{
		path        = "index.html",
		title       = home_src.title,
		short_title = "Home",
		description = home_src.description,
		section     = "home",
		is_doc      = false,
		body        = home_src.body,
	})

	// Guide.
	append(&pages, Site_Page_Spec{
		path        = "guide/index.html",
		title       = guide_src.title,
		short_title = "Guide",
		description = guide_src.description,
		section     = "guide",
		is_doc      = true,
		body        = guide_src.body,
		outline     = site_render_outline_headings(guide_src.headings),
		crumbs      = {{title = "Formula", path = "index.html"}},
		next        = {title = "Reference", path = "ref/index.html"},
	})

	// Reference index.
	append(&pages, Site_Page_Spec{
		path        = "ref/index.html",
		title       = "Reference · Formula Programming Language",
		short_title = "Reference",
		description = "Compiler-generated reference for Formula built-in and standard library modules.",
		section     = "ref",
		is_doc      = true,
		body        = ref_index_body,
		outline     = site_render_outline_headings(ref_index_headings),
		crumbs      = {{title = "Formula", path = "index.html"}},
		prev        = {title = "Guide", path = "guide/index.html"},
		next        = first_mod_link,
	})

	// Reference module pages.
	for mod, i in modules {
		mod_body := docs_render_module_body(compiler_path, mod, &idx) or_return
		mod_outline := docs_render_module_outline(mod)
		first_doc := doc_first_sentence(mod.doc)
		if first_doc == "" {
			first_doc = fmt.tprintf("API reference for Formula module %s.", mod.path)
		}
		prev_n := i == 0 ? Site_Neighbour{title = "Reference", path = "ref/index.html"} : Site_Neighbour{title = modules[i - 1].path, path = fmt.tprintf("ref/%s/index.html", modules[i - 1].slug)}
		next_n := i + 1 < len(modules) ? Site_Neighbour{title = modules[i + 1].path, path = fmt.tprintf("ref/%s/index.html", modules[i + 1].slug)} : Site_Neighbour{title = "Notes", path = "notes/index.html"}
		append(&pages, Site_Page_Spec{
			path        = fmt.tprintf("ref/%s/index.html", mod.slug),
			title       = fmt.tprintf("%s · Reference · Formula Programming Language", mod.path),
			short_title = mod.path,
			description = first_doc,
			section     = "ref",
			is_doc      = true,
			body        = mod_body,
			outline     = mod_outline,
			crumbs      = {{title = "Formula", path = "index.html"}, {title = "Reference", path = "ref/index.html"}},
			prev        = prev_n,
			next        = next_n,
		})
	}

	// Notes index + articles.
	append(&pages, Site_Page_Spec{
		path        = "notes/index.html",
		title       = notes_idx_src.title,
		short_title = "Notes",
		description = notes_idx_src.description,
		section     = "notes",
		is_doc      = true,
		body        = notes_idx_src.body,
		outline     = site_render_outline_headings(notes_idx_src.headings),
		crumbs      = {{title = "Formula", path = "index.html"}},
		prev        = last_mod_link,
		next        = {title = "Compiler Speed", path = "notes/speed/index.html"},
	})
	append(&pages, Site_Page_Spec{
		path        = "notes/speed/index.html",
		title       = speed_src.title,
		short_title = "Compiler Speed",
		description = speed_src.description,
		section     = "notes",
		is_doc      = true,
		body        = speed_src.body,
		outline     = site_render_outline_headings(speed_src.headings),
		crumbs      = {{title = "Formula", path = "index.html"}, {title = "Notes", path = "notes/index.html"}},
		prev        = {title = "Notes", path = "notes/index.html"},
		next        = {title = "Release Benchmarks", path = "notes/benchmarks/index.html"},
	})
	append(&pages, Site_Page_Spec{
		path        = "notes/benchmarks/index.html",
		title       = bench_src.title,
		short_title = "Release Benchmarks",
		description = bench_src.description,
		section     = "notes",
		is_doc      = true,
		body        = bench_src.body,
		outline     = site_render_outline_headings(bench_src.headings),
		crumbs      = {{title = "Formula", path = "index.html"}, {title = "Notes", path = "notes/index.html"}},
		prev        = {title = "Compiler Speed", path = "notes/speed/index.html"},
		next        = {title = "Architecture", path = "notes/architecture/index.html"},
	})
	append(&pages, Site_Page_Spec{
		path        = "notes/architecture/index.html",
		title       = arch_src.title,
		short_title = "Architecture",
		description = arch_src.description,
		section     = "notes",
		is_doc      = true,
		body        = arch_src.body,
		outline     = site_render_outline_headings(arch_src.headings),
		crumbs      = {{title = "Formula", path = "index.html"}, {title = "Notes", path = "notes/index.html"}},
		prev        = {title = "Release Benchmarks", path = "notes/benchmarks/index.html"},
		next        = {title = "Sources & Credits", path = "sources/index.html"},
	})
	append(&pages, Site_Page_Spec{
		path        = "sources/index.html",
		title       = sources_src.title,
		short_title = "Sources & Credits",
		description = sources_src.description,
		section     = "sources",
		is_doc      = true,
		body        = sources_src.body,
		outline     = site_render_outline_headings(sources_src.headings),
		crumbs      = {{title = "Formula", path = "index.html"}},
		prev        = {title = "Architecture", path = "notes/architecture/index.html"},
	})

	// 4. Write all framed HTML pages.
	for spec in pages {
		rendered := site_render_framed_page(spec, nav)
		out_path := fmt.tprintf("%s/%s", SITE_OUTPUT, spec.path)
		if err := os.make_directory_all(filepath.dir(out_path)); err != nil && err != .Exist {
			fmt.eprintfln("formula: cannot create %s: %v", filepath.dir(out_path), err)
			return false
		}
		if err := os.write_entire_file(out_path, transmute([]byte)rendered); err != nil {
			fmt.eprintfln("formula: cannot write %s: %v", out_path, err)
			return false
		}
	}

	// 5. Write unified site-wide search-index.json.
	search_entries := make([dynamic]Site_Search_Entry)
	append(&search_entries, Site_Search_Entry{
		label   = "SKILL.md (For agents)",
		name    = "SKILL.md",
		section = "agents",
		kind    = "skill",
		doc     = "Self-contained Formula language, CLI, build program, and reference guide for AI agents.",
		path    = "SKILL.md",
	})
	append(&search_entries, Site_Search_Entry{
		label   = "Guide",
		name    = "Guide",
		section = "guide",
		kind    = "guide",
		doc     = guide_src.description,
		path    = "guide/",
	})
	for h in guide_src.headings {
		if h.level == 2 {
			append(&search_entries, Site_Search_Entry{
				label   = fmt.tprintf("Guide: %s", h.title),
				name    = h.title,
				section = "guide",
				kind    = "guide",
				path    = fmt.tprintf("guide/#%s", h.id),
			})
		}
	}
	note_pages := [3]struct {
		title: string,
		path:  string,
		src:   Source_Page,
	}{
		{"Compiler Speed", "notes/speed/", speed_src},
		{"Release Benchmarks", "notes/benchmarks/", bench_src},
		{"Architecture", "notes/architecture/", arch_src},
	}
	for np in note_pages {
		append(&search_entries, Site_Search_Entry{
			label   = np.title,
			name    = np.title,
			section = "notes",
			kind    = "note",
			doc     = np.src.description,
			path    = np.path,
		})
		for h in np.src.headings {
			if h.level == 2 {
				append(&search_entries, Site_Search_Entry{
					label   = fmt.tprintf("%s: %s", np.title, h.title),
					name    = h.title,
					section = "notes",
					kind    = "note",
					path    = fmt.tprintf("%s#%s", np.path, h.id),
				})
			}
		}
	}
	append(&search_entries, Site_Search_Entry{
		label   = "Sources & Credits",
		name    = "Sources & Credits",
		section = "sources",
		kind    = "sources",
		doc     = sources_src.description,
		path    = "sources/",
	})
	for h in sources_src.headings {
		if h.level == 2 {
			append(&search_entries, Site_Search_Entry{
				label   = fmt.tprintf("Sources: %s", h.title),
				name    = h.title,
				section = "sources",
				kind    = "sources",
				path    = fmt.tprintf("sources/#%s", h.id),
			})
		}
	}
	for mod in modules {
		append(&search_entries, Site_Search_Entry{
			label     = mod.path,
			name      = mod.module,
			section   = "ref",
			kind      = "module",
			signature = fmt.tprintf("module %s", mod.module),
			doc       = doc_first_sentence(mod.doc),
			path      = fmt.tprintf("ref/%s/", mod.slug),
		})
		for d in mod.declarations {
			append(&search_entries, Site_Search_Entry{
				label     = fmt.tprintf("%s.%s", mod.module, d.name),
				name      = d.name,
				section   = "ref",
				kind      = d.kind,
				signature = d.signature,
				doc       = doc_first_sentence(d.doc),
				path      = fmt.tprintf("ref/%s/#%s", mod.slug, d.name),
			})
		}
	}
	search_bytes, marshal_err := json.marshal(search_entries[:])
	if marshal_err != nil {
		fmt.eprintfln("formula: cannot marshal search-index.json: %v", marshal_err)
		return false
	}
	if err := os.write_entire_file(fmt.tprintf("%s/search-index.json", SITE_OUTPUT), search_bytes); err != nil {
		fmt.eprintfln("formula: cannot write search-index.json: %v", err)
		return false
	}

	// 6. Verify zero broken internal links or #anchors across the entire site,
	// and verify SKILL.md frontmatter, canonical links, and module reference coverage.
	site_verify_all_links(SITE_OUTPUT) or_return
	site_verify_skill(SITE_OUTPUT, modules) or_return
	fmt.printfln("formula: the site is in %s", SITE_OUTPUT)
	return true
}

Source_Page :: struct {
	title:       string,
	description: string,
	body:        string,
	headings:    []Page_Heading,
}

site_read_source_page :: proc(file_path, compiler_path: string, extract_headings: bool) -> (page: Source_Page, ok: bool) {
	raw, err := os.read_entire_file(file_path, context.allocator)
	if err != nil {
		fmt.eprintfln("formula: cannot read %s: %v", file_path, err)
		return {}, false
	}
	text := string(raw)
	page.title = html_unescape(html_extract_tag(text, "<title>", "</title>"))
	page.description = html_unescape(html_extract_meta_desc(text))
	body := html_extract_tag(text, "<main>", "</main>")
	if body == "" {
		fmt.eprintfln("formula: %s has no <main>...</main>", file_path)
		return {}, false
	}
	if strings.contains(body, `<pre class="formula"><code>`) {
		body = site_highlight_html(compiler_path, body) or_return
	}
	if extract_headings {
		body, page.headings = site_process_headings(body)
	}
	page.body = strings.trim_space(body)
	return page, true
}

html_extract_tag :: proc(text, open, close: string) -> string {
	s := strings.index(text, open)
	if s < 0 {
		return ""
	}
	start := s + len(open)
	e := strings.index(text[start:], close)
	if e < 0 {
		return ""
	}
	return strings.trim_space(text[start:start + e])
}

html_extract_meta_desc :: proc(text: string) -> string {
	needle :: `<meta name="description" content="`
	s := strings.index(text, needle)
	if s < 0 {
		return ""
	}
	start := s + len(needle)
	e := strings.index_byte(text[start:], '"')
	if e < 0 {
		return ""
	}
	return html_unescape(text[start:start + e])
}

html_strip_tags :: proc(text: string) -> string {
	b := strings.builder_make()
	in_tag := false
	for i := 0; i < len(text); i += 1 {
		c := text[i]
		if c == '<' {
			in_tag = true
		} else if c == '>' {
			in_tag = false
		} else if !in_tag {
			strings.write_byte(&b, c)
		}
	}
	return html_unescape(strings.trim_space(strings.to_string(b)))
}

heading_slug :: proc(title: string, seen: ^map[string]int) -> string {
	b := strings.builder_make()
	prev_dash := true
	for i := 0; i < len(title); i += 1 {
		c := title[i]
		if c >= 'A' && c <= 'Z' {
			strings.write_byte(&b, c + 32)
			prev_dash = false
		} else if (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') {
			strings.write_byte(&b, c)
			prev_dash = false
		} else if !prev_dash {
			strings.write_byte(&b, '-')
			prev_dash = true
		}
	}
	base := strings.trim_right(strings.to_string(b), "-")
	if base == "" {
		base = "section"
	}
	count := seen^[base]
	seen^[base] = count + 1
	if count == 0 {
		return base
	}
	return fmt.tprintf("%s-%d", base, count + 1)
}

// Adds deterministic id="..." attributes to <h2> and <h3> headings lacking one,
// and returns the rewritten HTML plus extracted headings for the outline and search.
site_process_headings :: proc(html: string) -> (rewritten: string, headings: []Page_Heading) {
	b := strings.builder_make()
	out := make([dynamic]Page_Heading)
	seen := make(map[string]int)
	at := 0
	for at < len(html) {
		rel2 := strings.index(html[at:], "<h2")
		rel3 := strings.index(html[at:], "<h3")
		rel := -1
		level := 2
		if rel2 >= 0 && (rel3 < 0 || rel2 < rel3) {
			rel = rel2
			level = 2
		} else if rel3 >= 0 {
			rel = rel3
			level = 3
		}
		if rel < 0 {
			strings.write_string(&b, html[at:])
			break
		}
		start := at + rel
		after_tag := start + 3
		if after_tag >= len(html) || (html[after_tag] != '>' && html[after_tag] != ' ') {
			strings.write_string(&b, html[at:after_tag])
			at = after_tag
			continue
		}
		gt_rel := strings.index_byte(html[after_tag:], '>')
		if gt_rel < 0 {
			strings.write_string(&b, html[at:])
			break
		}
		tag_end := after_tag + gt_rel
		close_tag := level == 2 ? "</h2>" : "</h3>"
		close_rel := strings.index(html[tag_end + 1:], close_tag)
		if close_rel < 0 {
			strings.write_string(&b, html[at:])
			break
		}
		inner_start := tag_end + 1
		inner_end := inner_start + close_rel
		inner := html[inner_start:inner_end]
		title := html_strip_tags(inner)
		attrs := html[after_tag:tag_end]

		// Reuse existing id="..." if present, else generate one.
		id := ""
		if id_pos := strings.index(attrs, `id="`); id_pos >= 0 {
			id_s := id_pos + 4
			if id_e := strings.index_byte(attrs[id_s:], '"'); id_e >= 0 {
				id = attrs[id_s:id_s + id_e]
			}
		}
		strings.write_string(&b, html[at:start])
		if id == "" {
			id = heading_slug(title, &seen)
			fmt.sbprintf(&b, "<h%d id=\"%s\"%s>%s%s", level, id, attrs, inner, close_tag)
		} else {
			seen[id] = seen[id] + 1
			strings.write_string(&b, html[start:inner_end + len(close_tag)])
		}
		append(&out, Page_Heading{level = level, id = id, title = title})
		at = inner_end + len(close_tag)
	}
	return strings.to_string(b), out[:]
}

// Root prefix from a site-root relative page path ("index.html" -> "./", "guide/index.html" -> "../").
site_root_prefix :: proc(from_page: string) -> string {
	depth := strings.count(from_page, "/")
	if depth == 0 {
		return "./"
	}
	b := strings.builder_make()
	for _ in 0 ..< depth {
		strings.write_string(&b, "../")
	}
	return strings.to_string(b)
}

// Clean relative href from `from_page` to a site-root relative target (e.g. "guide/index.html" -> "../guide/").
site_href :: proc(from_page, target: string) -> string {
	root := site_root_prefix(from_page)
	clean := target
	anchor := ""
	if hash := strings.index_byte(target, '#'); hash >= 0 {
		clean = target[:hash]
		anchor = target[hash:]
	}
	if clean == "index.html" {
		return fmt.tprintf("%s%s", root, anchor)
	}
	if strings.has_suffix(clean, "/index.html") {
		dir := clean[:len(clean) - len("index.html")]
		return fmt.tprintf("%s%s%s", root, dir, anchor)
	}
	return fmt.tprintf("%s%s%s", root, clean, anchor)
}

site_canonical_url :: proc(page_path: string) -> string {
	if page_path == "index.html" {
		return fmt.tprintf("%s/", SITE_CANONICAL_BASE)
	}
	if strings.has_suffix(page_path, "/index.html") {
		return fmt.tprintf("%s/%s", SITE_CANONICAL_BASE, page_path[:len(page_path) - len("index.html")])
	}
	return fmt.tprintf("%s/%s", SITE_CANONICAL_BASE, page_path)
}

site_render_tree :: proc(from_page: string, nav: Site_Nav_Data) -> string {
	b := strings.builder_make()
	strings.write_string(&b, "<nav class=\"tree\" aria-label=\"Documentation\">\n<ul class=\"tree-sections\">\n")

	// Guide branch.
	guide_cur := from_page == "guide/index.html" ? ` aria-current="page"` : ""
	fmt.sbprintf(&b, "<li>\n<a href=\"%s\"%s>Guide</a>\n", site_href(from_page, "guide/index.html"), guide_cur)
	if len(nav.guide_headings) > 0 {
		strings.write_string(&b, "<ul class=\"tree-lines\">\n")
		for h in nav.guide_headings {
			if h.level != 2 {
				continue
			}
			href := from_page == "guide/index.html" ? fmt.tprintf("#%s", h.id) : site_href(from_page, fmt.tprintf("guide/index.html#%s", h.id))
			fmt.sbprintf(&b, "<li><a href=\"%s\">%s</a></li>\n", href, html_escape(h.title))
		}
		strings.write_string(&b, "</ul>\n")
	}
	strings.write_string(&b, "</li>\n")

	// Reference branch (grouped into base: and library/).
	ref_cur := from_page == "ref/index.html" ? ` aria-current="page"` : ""
	fmt.sbprintf(&b, "<li>\n<a href=\"%s\"%s>Reference</a>\n<ul class=\"tree-lines\">\n", site_href(from_page, "ref/index.html"), ref_cur)

	// base: group
	strings.write_string(&b, "<li>\n<span class=\"tree-group\">base:</span>\n<ul class=\"tree-lines\">\n")
	for mod in nav.modules {
		if !strings.has_prefix(mod.path, "base:") && !strings.has_prefix(mod.path, "library/base/") {
			continue
		}
		mod_page := fmt.tprintf("ref/%s/index.html", mod.slug)
		cur := from_page == mod_page ? ` aria-current="page"` : ""
		label := strings.has_prefix(mod.path, "library/base/") ? fmt.tprintf("base:%s", strings.trim_prefix(mod.path, "library/base/")) : mod.path
		fmt.sbprintf(
			&b,
			"<li><a class=\"tree-mono\" href=\"%s\"%s><span>%s</span><span class=\"tree-count\">%d</span></a></li>\n",
			site_href(from_page, mod_page),
			cur,
			html_escape(label),
			len(mod.declarations),
		)
	}
	strings.write_string(&b, "</ul>\n</li>\n")

	// library/ groups (3 layers).
	tree_layer_labels := [3]string{"core", "formats", "host"}
	for layer in 0 ..< 3 {
		fmt.sbprintf(&b, "<li>\n<span class=\"tree-group\">formula: (%s)</span>\n<ul class=\"tree-lines\">\n", tree_layer_labels[layer])
		for mod in nav.modules {
			if strings.has_prefix(mod.path, "base:") || strings.has_prefix(mod.path, "library/base/") {
				continue
			}
			if library_module_layer(mod.path) != layer {
				continue
			}
			mod_page := fmt.tprintf("ref/%s/index.html", mod.slug)
			cur := from_page == mod_page ? ` aria-current="page"` : ""
			label := strings.trim_prefix(mod.path, "library/")
			fmt.sbprintf(
				&b,
				"<li><a class=\"tree-mono\" href=\"%s\"%s><span>%s</span><span class=\"tree-count\">%d</span></a></li>\n",
				site_href(from_page, mod_page),
				cur,
				html_escape(label),
				len(mod.declarations),
			)
		}
		strings.write_string(&b, "</ul>\n</li>\n")
	}
	strings.write_string(&b, "</ul>\n</li>\n")

	// Notes branch.
	notes_cur := from_page == "notes/index.html" ? ` aria-current="page"` : ""
	fmt.sbprintf(&b, "<li>\n<a href=\"%s\"%s>Notes</a>\n<ul class=\"tree-lines\">\n", site_href(from_page, "notes/index.html"), notes_cur)
	note_links := [3]struct {
		title: string,
		path:  string,
	}{
		{"Compiler Speed", "notes/speed/index.html"},
		{"Release Benchmarks", "notes/benchmarks/index.html"},
		{"Architecture", "notes/architecture/index.html"},
	}
	for nl in note_links {
		cur := from_page == nl.path ? ` aria-current="page"` : ""
		fmt.sbprintf(&b, "<li><a href=\"%s\"%s>%s</a></li>\n", site_href(from_page, nl.path), cur, html_escape(nl.title))
	}
	strings.write_string(&b, "</ul>\n</li>\n")

	// Sources & Credits branch.
	sources_cur := from_page == "sources/index.html" ? ` aria-current="page"` : ""
	fmt.sbprintf(&b, "<li>\n<a href=\"%s\"%s>Sources &amp; Credits</a>\n</li>\n", site_href(from_page, "sources/index.html"), sources_cur)

	strings.write_string(&b, "</ul>\n</nav>\n")
	return strings.to_string(b)
}

site_render_outline_headings :: proc(headings: []Page_Heading) -> string {
	if len(headings) == 0 {
		return ""
	}
	b := strings.builder_make()
	strings.write_string(&b, "<details class=\"outline\">\n<summary>On this page</summary>\n<p class=\"outline-title\" aria-hidden=\"true\">On this page</p>\n<ul class=\"tree-lines\">\n")
	i := 0
	for i < len(headings) {
		h := headings[i]
		fmt.sbprintf(&b, "<li><a href=\"#%s\">%s</a>", h.id, html_escape(h.title))
		if h.level == 2 && i + 1 < len(headings) && headings[i + 1].level == 3 {
			strings.write_string(&b, "\n<ul class=\"tree-lines\">\n")
			i += 1
			for i < len(headings) && headings[i].level == 3 {
				fmt.sbprintf(&b, "<li><a href=\"#%s\">%s</a></li>\n", headings[i].id, html_escape(headings[i].title))
				i += 1
			}
			strings.write_string(&b, "</ul>\n")
		} else {
			i += 1
		}
		strings.write_string(&b, "</li>\n")
	}
	strings.write_string(&b, "</ul>\n</details>\n")
	return strings.to_string(b)
}

site_render_framed_page :: proc(spec: Site_Page_Spec, nav: Site_Nav_Data) -> string {
	b := strings.builder_make()
	root := site_root_prefix(spec.path)
	canonical := site_canonical_url(spec.path)
	layout_cls := spec.is_doc ? "layout-documentation" : "layout-presentation"

	fmt.sbprintf(&b, `<!doctype html>
<html lang="en">
<head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width, initial-scale=1">
<title>%s</title>
<meta name="description" content="%s">
<meta name="theme-color" content="#f7f5ef">
<link rel="canonical" href="%s">
<meta property="og:site_name" content="Formula Programming Language">
<meta property="og:type" content="website">
<meta property="og:title" content="%s">
<meta property="og:description" content="%s">
<meta property="og:url" content="%s">
<meta property="og:image" content="%s/og.png">
<meta property="og:image:width" content="1200">
<meta property="og:image:height" content="630">
<meta property="og:image:alt" content="Formula Programming Language">
<meta name="twitter:card" content="summary_large_image">
<meta name="twitter:title" content="%s">
<meta name="twitter:description" content="%s">
<meta name="twitter:image" content="%s/og.png">
<link rel="icon" href="%slogo.svg" type="image/svg+xml">
<link rel="stylesheet" href="%sstyle.css">
<script src="%shints.js" defer></script>
<script src="%snav.js" data-root="%s" defer></script>
</head>
<body class="section-%s %s">
<a class="skip" href="#content">Skip to the content</a>
`,
		html_escape(spec.title),
		html_escape(spec.description),
		canonical,
		html_escape(spec.title),
		html_escape(spec.description),
		canonical,
		SITE_CANONICAL_BASE,
		html_escape(spec.title),
		html_escape(spec.description),
		SITE_CANONICAL_BASE,
		root,
		root,
		root,
		root,
		root,
		spec.section,
		layout_cls,
	)

	// Sticky top bar + responsive mobile drawer + (on doc pages) left tree.
	guide_cur := spec.section == "guide" ? ` aria-current="page"` : ""
	ref_cur := spec.section == "ref" ? ` aria-current="page"` : ""
	notes_cur := spec.section == "notes" ? ` aria-current="page"` : ""
	sources_cur := spec.section == "sources" ? ` aria-current="page"` : ""

	fmt.sbprintf(&b, `<header class="bar">
<div class="bar-inner">
<a class="bar-home" href="%s"><img src="%slogo.svg" width="24" height="24" alt="">Formula</a>
<details class="bar-menu">
<summary class="bar-menu-button" aria-label="Menu"><svg class="icon icon-menu" viewBox="0 0 24 24" width="18" height="18" fill="none" stroke="currentColor" stroke-width="1.75" stroke-linecap="round" stroke-linejoin="round" aria-hidden="true"><path d="M4 12h16"/><path d="M4 6h16"/><path d="M4 18h16"/></svg><svg class="icon icon-close" viewBox="0 0 24 24" width="18" height="18" fill="none" stroke="currentColor" stroke-width="1.75" stroke-linecap="round" stroke-linejoin="round" aria-hidden="true"><path d="M18 6 6 18"/><path d="m6 6 12 12"/></svg><span class="bar-menu-name">Menu</span></summary>
<div class="bar-menu-content">
<nav class="bar-sections" aria-label="Sections">
<ul>
<li><a href="%s"%s>Guide</a></li>
<li><a href="%s"%s>Reference</a></li>
<li><a href="%s"%s>Notes</a></li>
<li><a href="%s"%s>Sources</a></li>
<li><a href="%s">GitHub</a></li>
</ul>
</nav>
<div class="search" role="search">
<label class="search-label" for="site-search-input">Search</label>
<input id="site-search-input" type="search" placeholder="Search (/)" autocomplete="off">
<div id="site-search-panel" class="search-panel" hidden>
<ul id="site-search-list" class="search-list"></ul>
</div>
</div>
`,
		site_href(spec.path, "index.html"),
		root,
		site_href(spec.path, "guide/index.html"), guide_cur,
		site_href(spec.path, "ref/index.html"), ref_cur,
		site_href(spec.path, "notes/index.html"), notes_cur,
		site_href(spec.path, "sources/index.html"), sources_cur,
		GITHUB_REPO,
	)

	if spec.is_doc {
		strings.write_string(&b, site_render_tree(spec.path, nav))
	}
	strings.write_string(&b, "</div>\n</details>\n</div>\n</header>\n")

	// Main content.
	if spec.is_doc {
		strings.write_string(&b, "<main id=\"content\" class=\"documentation\">\n")
		if spec.outline != "" {
			strings.write_string(&b, spec.outline)
		}
		strings.write_string(&b, "<div class=\"text\">\n")
		if len(spec.crumbs) > 0 {
			strings.write_string(&b, "<nav class=\"crumbs\" aria-label=\"Breadcrumbs\">\n<ol>\n")
			for c in spec.crumbs {
				fmt.sbprintf(&b, "<li><a href=\"%s\">%s</a></li>\n", site_href(spec.path, c.path), html_escape(c.title))
			}
			fmt.sbprintf(&b, "<li aria-current=\"page\">%s</li>\n</ol>\n</nav>\n", html_escape(spec.short_title))
		}
		strings.write_string(&b, spec.body)
		strings.write_byte(&b, '\n')
		if spec.prev.path != "" || spec.next.path != "" {
			strings.write_string(&b, "<nav class=\"neighbours\" aria-label=\"Previous and next\">\n")
			if spec.prev.path != "" {
				fmt.sbprintf(&b, "<a class=\"neighbours-prev\" href=\"%s\">&larr; %s</a>\n", site_href(spec.path, spec.prev.path), html_escape(spec.prev.title))
			}
			if spec.next.path != "" {
				fmt.sbprintf(&b, "<a class=\"neighbours-next\" href=\"%s\">%s &rarr;</a>\n", site_href(spec.path, spec.next.path), html_escape(spec.next.title))
			}
			strings.write_string(&b, "</nav>\n")
		}
		strings.write_string(&b, "</div>\n</main>\n")
	} else {
		strings.write_string(&b, "<main id=\"content\" class=\"page\">\n")
		strings.write_string(&b, spec.body)
		strings.write_string(&b, "\n</main>\n")
	}

	// Consistent footer across all pages.
	fmt.sbprintf(&b, `<footer class="foot">
<div class="foot-inner">
<span>Formula Programming Language</span>
<span><a href="%s">Guide</a> &middot; <a href="%s">Reference</a> &middot; <a href="%s">Notes</a> &middot; <a href="%s">Sources &amp; Credits</a> &middot; <a href="%s">For agents</a> &middot; <a href="%s">GitHub</a></span>
</div>
</footer>
</body>
</html>
`,
		site_href(spec.path, "guide/index.html"),
		site_href(spec.path, "ref/index.html"),
		site_href(spec.path, "notes/index.html"),
		site_href(spec.path, "sources/index.html"),
		site_href(spec.path, "SKILL.md"),
		GITHUB_REPO,
	)

	return strings.to_string(b)
}

site_copy_assets :: proc(from, to: string) -> bool {
	if error := os.make_directory_all(to); error != nil && error != .Exist {
		fmt.eprintfln("formula: cannot create the folder %s: %v", to, error)
		return false
	}
	entries := entries_sorted(from) or_return
	for entry in entries {
		source := fmt.tprintf("%s/%s", from, entry.name)
		target := fmt.tprintf("%s/%s", to, entry.name)
		if entry.type == .Directory {
			site_copy_assets(source, target) or_return
		} else if !strings.has_prefix(entry.name, ".") && !strings.has_suffix(entry.name, ".html") {
			site_copy_raw(source, target) or_return
		}
	}
	return true
}

site_copy_raw :: proc(from, to: string) -> bool {
	data, error := os.read_entire_file(from, context.allocator)
	if error != nil {
		fmt.eprintfln("formula: cannot read %s: %v", from, error)
		return false
	}
	if write_error := os.write_entire_file(to, data); write_error != nil {
		fmt.eprintfln("formula: cannot write %s: %v", to, write_error)
		return false
	}
	return true
}

// Collects all .html file paths under `dir` relative to `base_dir`.
site_collect_html_files :: proc(base_dir, dir: string, out: ^[dynamic]string) -> bool {
	entries := entries_sorted(dir) or_return
	for entry in entries {
		full := fmt.tprintf("%s/%s", dir, entry.name)
		if entry.type == .Directory {
			site_collect_html_files(base_dir, full, out) or_return
		} else if entry.type == .Regular && strings.has_suffix(entry.name, ".html") {
			rel := strings.trim_prefix(full, fmt.tprintf("%s/", base_dir))
			append(out, rel)
		}
	}
	return true
}

// Verifies every internal href and src (and every #anchor) across ALL generated HTML pages.
site_verify_all_links :: proc(root_dir: string) -> bool {
	html_files := make([dynamic]string)
	site_collect_html_files(root_dir, root_dir, &html_files) or_return
	if len(html_files) == 0 {
		fmt.eprintln("formula: no HTML files generated in build/site")
		return false
	}

	anchors := make(map[string]map[string]bool)
	contents := make(map[string]string)

	for rel in html_files {
		full := fmt.tprintf("%s/%s", root_dir, rel)
		raw, err := os.read_entire_file(full, context.allocator)
		if err != nil {
			fmt.eprintfln("formula: cannot read %s: %v", full, err)
			return false
		}
		text := string(raw)
		contents[rel] = text
		ids := make(map[string]bool)
		at := 0
		for {
			pos := strings.index(text[at:], `id="`)
			if pos < 0 {
				break
			}
			s := at + pos + 4
			e := strings.index_byte(text[s:], '"')
			if e < 0 {
				break
			}
			ids[text[s:s + e]] = true
			at = s + e + 1
		}
		anchors[rel] = ids
	}

	ok := true
	attrs := [2]string{`href="`, `src="`}
	for rel, text in contents {
		page_dir := filepath.dir(fmt.tprintf("%s/%s", root_dir, rel))
		for attr in attrs {
			at := 0
			for {
				pos := strings.index(text[at:], attr)
				if pos < 0 {
					break
				}
				// Ensure we didn't match data-href=" or similar.
				before := at + pos - 1
				s := at + pos + len(attr)
				e := strings.index_byte(text[s:], '"')
				if e < 0 {
					break
				}
				val := text[s:s + e]
				at = s + e + 1
				if before >= 0 && text[before] != ' ' && text[before] != '\n' && text[before] != '\t' {
					continue
				}
				if strings.has_prefix(val, "http://") || strings.has_prefix(val, "https://") ||
				   strings.has_prefix(val, "mailto:") || strings.has_prefix(val, "data:") {
					continue
				}
				target_part := val
				target_anchor := ""
				if hash := strings.index_byte(val, '#'); hash >= 0 {
					target_part = val[:hash]
					target_anchor = val[hash + 1:]
				}
				target_full := ""
				if target_part == "" {
					target_full = fmt.tprintf("%s/%s", root_dir, rel)
				} else {
					joined := fmt.tprintf("%s/%s", page_dir, target_part)
					if strings.has_suffix(target_part, "/") {
						joined = fmt.tprintf("%sindex.html", joined)
					}
					cleaned, _ := filepath.clean(joined)
					target_full = cleaned
				}
				if !os.exists(target_full) {
					fmt.eprintfln("formula: broken link in %s: %s (missing %s)", rel, val, target_full)
					ok = false
					continue
				}
				if target_anchor != "" {
					target_rel := strings.trim_prefix(target_full, fmt.tprintf("%s/", root_dir))
					if ids, has_file := anchors[target_rel]; !has_file || !ids[target_anchor] {
						fmt.eprintfln("formula: broken anchor in %s: %s (missing #%s in %s)", rel, val, target_anchor, target_rel)
						ok = false
					}
				}
			}
		}
	}
	return ok
}

// Verifies build/site/SKILL.md: YAML frontmatter, every canonical site URL
// resolves to an existing output file, and every documented module ref page is
// listed so the agent skill index never drifts from the reference docs.
site_verify_skill :: proc(root_dir: string, modules: []Doc_Module) -> bool {
	skill_path := fmt.tprintf("%s/SKILL.md", root_dir)
	raw, err := os.read_entire_file(skill_path, context.allocator)
	if err != nil {
		fmt.eprintfln("formula: missing %s: %v", skill_path, err)
		return false
	}
	text := string(raw)
	if !strings.has_prefix(text, "---\n") {
		fmt.eprintln("formula: site/SKILL.md must start with YAML frontmatter (---)")
		return false
	}
	end_fm := strings.index(text[4:], "\n---\n")
	if end_fm < 0 {
		fmt.eprintln("formula: site/SKILL.md YAML frontmatter is not closed with ---")
		return false
	}
	fm := text[4:4 + end_fm]
	if !strings.contains(fm, "name: formula") || !strings.contains(fm, "description:") {
		fmt.eprintln("formula: site/SKILL.md frontmatter must declare name: formula and description:")
		return false
	}

	ok := true
	prefix := fmt.tprintf("%s/", SITE_CANONICAL_BASE)
	at := 0
	for {
		pos := strings.index(text[at:], prefix)
		if pos < 0 {
			break
		}
		s := at + pos + len(prefix)
		e := s
		for e < len(text) {
			c := text[e]
			if c == ')' || c == ']' || c == '`' || c == '"' || c == '\'' || c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '>' {
				break
			}
			e += 1
		}
		rel := text[s:e]
		at = e
		if hash := strings.index_byte(rel, '#'); hash >= 0 {
			rel = rel[:hash]
		}
		if rel == "" || strings.has_suffix(rel, "/") {
			rel = fmt.tprintf("%sindex.html", rel)
		}
		target := fmt.tprintf("%s/%s", root_dir, rel)
		if !os.exists(target) {
			fmt.eprintfln("formula: broken link in site/SKILL.md: %s%s (missing %s)", prefix, rel, target)
			ok = false
		}
	}

	for mod in modules {
		expected := fmt.tprintf("%s/ref/%s/", SITE_CANONICAL_BASE, mod.slug)
		if !strings.contains(text, expected) {
			fmt.eprintfln("formula: site/SKILL.md is missing reference link for %s (%s)", mod.path, expected)
			ok = false
		}
	}
	return ok
}
