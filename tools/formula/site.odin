package formula_tool

import "core:fmt"
import "core:os"
import "core:path/filepath"
import "core:strings"

SITE_SOURCE :: "site"
SITE_OUTPUT :: "build/site"

// The logo files that the site shows, from docs/, where the README finds them too.
@(rodata)
SITE_SHARED := [?]string{"docs/logo.svg", "docs/wordmark.svg"}

// Builds the static site into build/site: copies site/ and shared assets,
// highlights `<pre class="formula">` blocks via `formula tokens`, generates
// compiler-backed API reference pages under build/site/ref/ via `formula docs`,
// and verifies all internal links.
site :: proc() -> bool {
	compiler_ensure() or_return
	compiler_path := "build/clang/formula"
	site_copy_folder(compiler_path, SITE_SOURCE, SITE_OUTPUT) or_return
	for path in SITE_SHARED {
		site_copy_file(compiler_path, path, fmt.tprintf("%s/%s", SITE_OUTPUT, filepath.base(path))) or_return
	}
	site_generate_reference(compiler_path) or_return
	fmt.printfln("formula: the site is in %s", SITE_OUTPUT)
	return true
}

site_copy_folder :: proc(compiler_path, from, to: string) -> bool {
	if error := os.make_directory_all(to); error != nil && error != .Exist {
		fmt.eprintfln("formula: cannot create the folder %s: %v", to, error)
		return false
	}
	entries := entries_sorted(from) or_return
	for entry in entries {
		source := fmt.tprintf("%s/%s", from, entry.name)
		target := fmt.tprintf("%s/%s", to, entry.name)
		if entry.type == .Directory {
			site_copy_folder(compiler_path, source, target) or_return
		} else if !strings.has_prefix(entry.name, ".") {
			site_copy_file(compiler_path, source, target) or_return
		}
	}
	return true
}

site_copy_file :: proc(compiler_path, from, to: string) -> bool {
	data, error := os.read_entire_file(from, context.allocator)
	if error != nil {
		fmt.eprintfln("formula: cannot read %s: %v", from, error)
		return false
	}
	out := data
	if strings.has_suffix(from, ".html") && strings.contains(string(data), `<pre class="formula"><code>`) {
		highlighted := site_highlight_html(compiler_path, string(data)) or_return
		out = transmute([]byte)highlighted
	}
	if write_error := os.write_entire_file(to, out); write_error != nil {
		fmt.eprintfln("formula: cannot write %s: %v", to, write_error)
		return false
	}
	return true
}
