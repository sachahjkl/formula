package formula_tool

import "core:encoding/json"
import "core:fmt"
import "core:os"
import "core:path/filepath"
import "core:strings"

GITHUB_BLOB :: "https://github.com/sachahjkl/formula/blob/master"

Token_Span :: struct {
	k: string,
	s: int,
	e: int,
}

Token_Response :: struct {
	tokens: []Token_Span,
}

Doc_Interface :: struct {
	param: string,
	iface: string `json:"interface"`,
}

Doc_Field :: struct {
	name:     string,
	type:     string,
	offset:   int,
	size:     int,
	is_using: bool `json:"using"`,
	doc:      string,
}

Doc_Enum_Member :: struct {
	name:  string,
	value: i64,
	doc:   string,
}

Doc_Variant :: struct {
	type: string,
	doc:  string,
}

Doc_Param :: struct {
	name:        string,
	type:        string,
	default_val: string `json:"default"`,
}

Doc_Decl :: struct {
	name:          string,
	kind:          string,
	file:          string,
	line:          int,
	is_private:    bool `json:"private"`,
	signature:     string,
	doc:           string,
	attributes:    []string,
	interfaces:    []Doc_Interface,
	where_clauses: []string `json:"where"`,
	refs:          []string,
	polymorphic:   bool,
	size:          int,
	align:         int,
	packed:        bool,
	raw_union:     bool,
	fields:        []Doc_Field,
	backing:       string,
	members:       []Doc_Enum_Member,
	group_members: []string,
	variants:      []Doc_Variant,
	call_form:     string,
	params:        []Doc_Param,
	results:       []Doc_Param,
	type:          string,
}

// Separate struct for proc_group members since `members` is []string for proc_group
// and []Doc_Enum_Member for enum. We handle proc_group via `refs` (which holds all
// member names in declaration order).
Doc_Module :: struct {
	module:       string,
	path:         string,
	slug:         string,
	doc:          string,
	files:        []string,
	declarations: []Doc_Decl,
}

Symbol_Entry :: struct {
	module_name:    string,
	module_path:    string,
	slug:           string,
	name:           string,
	kind:           string,
	signature:      string,
	first_sentence: string,
	url:            string,
	taken_by:       [dynamic]Ref_Target,
	returned_by:    [dynamic]Ref_Target,
	used_in:        [dynamic]Ref_Target,
}

Ref_Target :: struct {
	label:          string,
	url:            string,
	signature:      string,
	first_sentence: string,
}

Symbol_Index :: struct {
	by_qualified: map[string]^Symbol_Entry, // "mod.Sym" -> entry
	by_name:      map[string][dynamic]^Symbol_Entry,
	modules:      map[string]string,        // mod_name -> slug
	all:          [dynamic]^Symbol_Entry,
}

// Ensures build/clang/formula exists and build/modus is translated when MODUS_SOURCE is set.
compiler_ensure :: proc() -> bool {
	if !os.exists(compiler_path_for("clang")) {
		sources := sources_collect() or_return
		compiler_build(.Clang, false, sources) or_return
	}
	if !os.exists(MODUS_FOLDER) {
		source, found := os.lookup_env("MODUS_SOURCE", context.allocator)
		if found && source != "" {
			translate() or_return
		}
	}
	return true
}

doc_slug_for_path :: proc(path: string) -> string {
	if strings.has_prefix(path, "base:") {
		return fmt.tprintf("base-%s", strings.trim_prefix(path, "base:"))
	}
	trimmed := strings.trim_prefix(path, "library/")
	slug, _ := strings.replace_all(trimmed, "/", "-")
	return slug
}

docs_discover_library_dirs :: proc(folder: string, out: ^[dynamic]string) -> bool {
	if !os.exists(folder) {
		return true
	}
	entries := entries_sorted(folder) or_return
	has_fm := false
	for entry in entries {
		if entry.type == .Regular && strings.has_suffix(entry.name, ".fm") {
			has_fm = true
		}
	}
	if has_fm {
		append(out, folder)
	}
	for entry in entries {
		if entry.type == .Directory && !strings.has_prefix(entry.name, ".") {
			sub := fmt.tprintf("%s/%s", folder, entry.name)
			docs_discover_library_dirs(sub, out) or_return
		}
	}
	return true
}

docs_folder_needs_modus :: proc(folder: string) -> bool {
	entries, ok := entries_sorted(folder)
	if !ok {
		return false
	}
	for entry in entries {
		if entry.type == .Regular && strings.has_suffix(entry.name, ".fm") {
			data, err := os.read_entire_file(fmt.tprintf("%s/%s", folder, entry.name), context.allocator)
			if err == nil && strings.contains(string(data), "\"modus:") {
				return true
			}
		}
	}
	return false
}

docs_discover_targets :: proc() -> (targets: []string, ok: bool) {
	list: [dynamic]string
	// Built-in modules first.
	append(&list, "base:builtin", "base:compiler", "base:intrinsics", "base:target", "base:runtime")
	lib_dirs: [dynamic]string
	docs_discover_library_dirs("library", &lib_dirs) or_return
	has_modus := os.exists(MODUS_FOLDER)
	for dir in lib_dirs {
		if docs_folder_needs_modus(dir) && !has_modus {
			continue
		}
		append(&list, dir)
	}
	return list[:], true
}

docs_run_command :: proc(compiler_path, target: string) -> (output: []byte, ok: bool) {
	if err := os.make_directory_all("build/tmp"); err != nil && err != .Exist {
		fmt.eprintfln("formula: cannot create build/tmp: %v", err)
		return nil, false
	}
	cmd: [dynamic]string
	append(&cmd, compiler_path)
	if os.exists(MODUS_FOLDER) {
		append(&cmd, "--collection", fmt.tprintf("modus=%s/library/modus", MODUS_FOLDER))
	}
	append(&cmd, "docs", target)
	// Redirect through a file rather than a pipe: under load a pipe reader can
	// lose the tail of a fast-exiting child process's stdout.
	state, out := command_to_file(cmd[:], "build/tmp/docs_output.json") or_return
	if state.exit_code != 0 {
		fmt.eprintfln("formula: formula docs %s failed (exit %d):\n%s", target, state.exit_code, string(out))
		return nil, false
	}
	return out, true
}

// Decodes one module JSON emitted by `formula docs`.
// Note: for proc_group declarations, `members` in JSON is []string while enum uses []Doc_Enum_Member,
// so we parse declarations cleanly via json.parse when needed or direct unmarshal on non-proc_group.
docs_parse_module :: proc(raw: []byte, slug: string) -> (mod: Doc_Module, ok: bool) {
	val, parse_err := json.parse(raw)
	if parse_err != .None {
		fmt.eprintfln("formula: invalid JSON from formula docs (%s): %v", slug, parse_err)
		return {}, false
	}
	root, is_obj := val.(json.Object)
	if !is_obj {
		fmt.eprintfln("formula: expected JSON object from formula docs (%s)", slug)
		return {}, false
	}
	mod.module = json_str(root, "module")
	mod.path = json_str(root, "path")
	mod.slug = slug
	mod.doc = json_str(root, "doc")
	mod.files = json_str_array(root, "files")
	if decls_val, has_decls := root["declarations"]; has_decls {
		if decls_arr, is_arr := decls_val.(json.Array); is_arr {
			decls := make([dynamic]Doc_Decl, 0, len(decls_arr))
			for item in decls_arr {
				dobj, d_ok := item.(json.Object)
				if !d_ok {
					continue
				}
				d := Doc_Decl{
					name          = json_str(dobj, "name"),
					kind          = json_str(dobj, "kind"),
					file          = json_str(dobj, "file"),
					line          = json_int(dobj, "line"),
					is_private    = json_bool(dobj, "private"),
					signature     = json_str(dobj, "signature"),
					doc           = json_str(dobj, "doc"),
					attributes    = json_str_array(dobj, "attributes"),
					where_clauses = json_str_array(dobj, "where"),
					refs          = json_str_array(dobj, "refs"),
					polymorphic   = json_bool(dobj, "polymorphic"),
					size          = json_int(dobj, "size"),
					align         = json_int(dobj, "align"),
					packed        = json_bool(dobj, "packed"),
					raw_union     = json_bool(dobj, "raw_union"),
					backing       = json_str(dobj, "backing"),
					call_form     = json_str(dobj, "call_form"),
					type          = json_str(dobj, "type"),
				}
				if iv, has_i := dobj["interfaces"]; has_i {
					if iarr, i_ok := iv.(json.Array); i_ok {
						ifaces := make([dynamic]Doc_Interface, 0, len(iarr))
						for it in iarr {
							if io, ok2 := it.(json.Object); ok2 {
								append(&ifaces, Doc_Interface{
									param = json_str(io, "param"),
									iface = json_str(io, "interface"),
								})
							}
						}
						d.interfaces = ifaces[:]
					}
				}
				if fv, has_f := dobj["fields"]; has_f {
					if farr, f_ok := fv.(json.Array); f_ok {
						fields := make([dynamic]Doc_Field, 0, len(farr))
						for ft in farr {
							if fo, ok2 := ft.(json.Object); ok2 {
								append(&fields, Doc_Field{
									name     = json_str(fo, "name"),
									type     = json_str(fo, "type"),
									offset   = json_int(fo, "offset"),
									size     = json_int(fo, "size"),
									is_using = json_bool(fo, "using"),
									doc      = json_str(fo, "doc"),
								})
							}
						}
						d.fields = fields[:]
					}
				}
				if d.kind == "enum" {
					if mv, has_m := dobj["members"]; has_m {
						if marr, m_ok := mv.(json.Array); m_ok {
							members := make([dynamic]Doc_Enum_Member, 0, len(marr))
							for mt in marr {
								if mo, ok2 := mt.(json.Object); ok2 {
									append(&members, Doc_Enum_Member{
										name  = json_str(mo, "name"),
										value = i64(json_int(mo, "value")),
										doc   = json_str(mo, "doc"),
									})
								}
							}
							d.members = members[:]
						}
					}
				} else if d.kind == "proc_group" {
					d.group_members = json_str_array(dobj, "members")
					if len(d.group_members) == 0 {
						d.group_members = d.refs
					}
				}
				if vv, has_v := dobj["variants"]; has_v {
					if varr, v_ok := vv.(json.Array); v_ok {
						variants := make([dynamic]Doc_Variant, 0, len(varr))
						for vt in varr {
							if vo, ok2 := vt.(json.Object); ok2 {
								append(&variants, Doc_Variant{
									type = json_str(vo, "type"),
									doc  = json_str(vo, "doc"),
								})
							}
						}
						d.variants = variants[:]
					}
				}
				d.params = json_param_array(dobj, "params")
				d.results = json_param_array(dobj, "results")
				append(&decls, d)
			}
			mod.declarations = decls[:]
		}
	}
	return mod, true
}

json_str :: proc(obj: json.Object, key: string) -> string {
	if v, ok := obj[key]; ok {
		if s, is_s := v.(json.String); is_s {
			return s
		}
	}
	return ""
}

json_int :: proc(obj: json.Object, key: string) -> int {
	if v, ok := obj[key]; ok {
		#partial switch n in v {
		case json.Integer:
			return int(n)
		case json.Float:
			return int(n)
		}
	}
	return 0
}

json_bool :: proc(obj: json.Object, key: string) -> bool {
	if v, ok := obj[key]; ok {
		if b, is_b := v.(json.Boolean); is_b {
			return b
		}
	}
	return false
}

json_str_array :: proc(obj: json.Object, key: string) -> []string {
	v, ok := obj[key]
	if !ok {
		return nil
	}
	arr, is_arr := v.(json.Array)
	if !is_arr {
		return nil
	}
	out := make([dynamic]string, 0, len(arr))
	for item in arr {
		if s, is_s := item.(json.String); is_s {
			append(&out, s)
		}
	}
	return out[:]
}

json_param_array :: proc(obj: json.Object, key: string) -> []Doc_Param {
	v, ok := obj[key]
	if !ok {
		return nil
	}
	arr, is_arr := v.(json.Array)
	if !is_arr {
		return nil
	}
	out := make([dynamic]Doc_Param, 0, len(arr))
	for item in arr {
		if po, is_obj := item.(json.Object); is_obj {
			append(&out, Doc_Param{
				name        = json_str(po, "name"),
				type        = json_str(po, "type"),
				default_val = json_str(po, "default"),
			})
		}
	}
	return out[:]
}

docs_collect_modules :: proc(compiler_path: string) -> (modules: []Doc_Module, ok: bool) {
	targets := docs_discover_targets() or_return
	list := make([dynamic]Doc_Module, 0, len(targets))
	for target in targets {
		raw := docs_run_command(compiler_path, target) or_return
		mod := docs_parse_module(raw, doc_slug_for_path(target)) or_return
		append(&list, mod)
	}
	return list[:], true
}

doc_first_sentence :: proc(doc: string) -> string {
	trimmed := strings.trim_space(doc)
	if trimmed == "" {
		return ""
	}
	// Stop at blank line or fenced code block.
	lines := strings.split_lines(trimmed)
	b := strings.builder_make()
	for line in lines {
		t := strings.trim_space(line)
		if t == "" || strings.has_prefix(t, "```") {
			break
		}
		if strings.builder_len(b) > 0 {
			strings.write_byte(&b, ' ')
		}
		strings.write_string(&b, t)
	}
	para := strings.to_string(b)
	// Strip backticks for plain tooltip display.
	clean, _ := strings.replace_all(para, "`", "")
	// Truncate at first sentence ending (". ") if long.
	if idx := strings.index(clean, ". "); idx >= 0 {
		return clean[:idx + 1]
	}
	return clean
}

ref_target_add_unique :: proc(list: ^[dynamic]Ref_Target, target: Ref_Target) {
	for item in list^ {
		if item.url == target.url {
			return
		}
	}
	append(list, target)
}

symbol_resolve :: proc(idx: ^Symbol_Index, current_mod, raw_ref: string) -> ^Symbol_Entry {
	if idx == nil || raw_ref == "" {
		return nil
	}
	if dot := strings.index_byte(raw_ref, '.'); dot > 0 && dot + 1 < len(raw_ref) {
		if entry, ok := idx.by_qualified[raw_ref]; ok {
			return entry
		}
		return nil
	}
	if current_mod != "" {
		qual := fmt.tprintf("%s.%s", current_mod, raw_ref)
		if entry, ok := idx.by_qualified[qual]; ok {
			return entry
		}
	}
	if entry, ok := idx.by_qualified[fmt.tprintf("builtin.%s", raw_ref)]; ok {
		return entry
	}
	if entries, ok := idx.by_name[raw_ref]; ok && len(entries) == 1 {
		return entries[0]
	}
	return nil
}

type_text_mentions_ref :: proc(type_text, ref_name: string) -> bool {
	if type_text == "" || ref_name == "" {
		return false
	}
	if strings.contains(type_text, ref_name) {
		return true
	}
	// Also match unqualified suffix when ref is mod.Sym and printed type is Sym.
	if dot := strings.index_byte(ref_name, '.'); dot >= 0 && dot + 1 < len(ref_name) {
		short_name := ref_name[dot + 1:]
		if strings.contains(type_text, short_name) {
			return true
		}
	}
	return false
}

docs_build_index :: proc(modules: []Doc_Module) -> Symbol_Index {
	idx: Symbol_Index
	for mod in modules {
		idx.modules[mod.module] = mod.slug
		for decl in mod.declarations {
			entry := new(Symbol_Entry)
			entry.module_name = mod.module
			entry.module_path = mod.path
			entry.slug = mod.slug
			entry.name = decl.name
			entry.kind = decl.kind
			entry.signature = decl.signature
			entry.first_sentence = doc_first_sentence(decl.doc)
			entry.url = fmt.tprintf("../%s/#%s", mod.slug, decl.name)
			qual := fmt.tprintf("%s.%s", mod.module, decl.name)
			idx.by_qualified[qual] = entry
			if _, ok := idx.by_name[decl.name]; !ok {
				idx.by_name[decl.name] = make([dynamic]^Symbol_Entry)
			}
			list := idx.by_name[decl.name]
			append(&list, entry)
			idx.by_name[decl.name] = list
			append(&idx.all, entry)
		}
	}
	// Build reverse references ("Taken by", "Returned by", "Used in").
	for mod in modules {
		for decl in mod.declarations {
			self_url := fmt.tprintf("../%s/#%s", mod.slug, decl.name)
			src := Ref_Target{
				label          = fmt.tprintf("%s.%s", mod.module, decl.name),
				url            = self_url,
				signature      = decl.signature,
				first_sentence = doc_first_sentence(decl.doc),
			}
			for ref_name in decl.refs {
				target := symbol_resolve(&idx, mod.module, ref_name)
				if target == nil || target.url == self_url {
					continue
				}
				placed := false
				if decl.kind == "proc" {
					for p in decl.params {
						if type_text_mentions_ref(p.type, ref_name) {
							ref_target_add_unique(&target.taken_by, src)
							placed = true
						}
					}
					for r in decl.results {
						if type_text_mentions_ref(r.type, ref_name) {
							ref_target_add_unique(&target.returned_by, src)
							placed = true
						}
					}
					// Built-in compiler procs store signature text without AST params/results.
					if !placed && len(decl.params) == 0 && len(decl.results) == 0 {
						left := decl.signature
						right := ""
						if arrow := strings.index(decl.signature, "->"); arrow >= 0 {
							left = decl.signature[:arrow]
							right = decl.signature[arrow + 2:]
						}
						if type_text_mentions_ref(left, ref_name) {
							ref_target_add_unique(&target.taken_by, src)
							placed = true
						}
						if type_text_mentions_ref(right, ref_name) {
							ref_target_add_unique(&target.returned_by, src)
							placed = true
						}
					}
				}
				if !placed {
					ref_target_add_unique(&target.used_in, src)
				}
			}
		}
	}
	return idx
}

html_escape :: proc(text: string) -> string {
	b := strings.builder_make()
	for i := 0; i < len(text); i += 1 {
		switch text[i] {
		case '&':
			strings.write_string(&b, "&amp;")
		case '<':
			strings.write_string(&b, "&lt;")
		case '>':
			strings.write_string(&b, "&gt;")
		case '"':
			strings.write_string(&b, "&quot;")
		case:
			strings.write_byte(&b, text[i])
		}
	}
	return strings.to_string(b)
}

html_unescape :: proc(text: string) -> string {
	s := text
	s, _ = strings.replace_all(s, "&lt;", "<")
	s, _ = strings.replace_all(s, "&gt;", ">")
	s, _ = strings.replace_all(s, "&quot;", "\"")
	s, _ = strings.replace_all(s, "&amp;", "&")
	return s
}

formula_standard_hint :: proc(kind, tok: string) -> (title: string, hint: string, ok: bool) {
	// Built-in primitive types can arrive as either "ty" or "kw" (for example `typeid`).
	switch tok {
	case "bool":
		return "", "Boolean value (true or false, 1 byte).", true
	case "b8", "b16", "b32", "b64":
		return "", "Fixed-width boolean stored in an integer of the named bit width.", true
	case "i8", "i16", "i32", "i64", "i128":
		return "", "Signed two's-complement integer; arithmetic wraps on overflow.", true
	case "u8", "u16", "u32", "u64", "u128", "byte":
		return "", "Unsigned integer; arithmetic wraps on overflow.", true
	case "int":
		return "", "Signed machine-width integer (64-bit on x86-64).", true
	case "uint":
		return "", "Unsigned machine-width integer (64-bit on x86-64).", true
	case "uintptr":
		return "", "Unsigned integer wide enough to hold a memory address.", true
	case "f32":
		return "", "IEEE 754 single-precision (32-bit) floating-point number.", true
	case "f64":
		return "", "IEEE 754 double-precision (64-bit) floating-point number.", true
	case "rune":
		return "", "Unicode scalar value (32-bit signed code point).", true
	case "string":
		return "", "Immutable UTF-8 byte slice (pointer + byte length).", true
	case "cstring":
		return "", "NUL-terminated byte pointer for C and firmware borders.", true
	case "rawptr":
		return "", "Untyped memory address (equivalent to C void*).", true
	case "typeid":
		return "", "Unique compile-time and runtime type identifier.", true
	case "builtin":
		return "", "Compiler built-in procedure evaluated or lowered directly by formula.", true
	}

	if len(tok) >= 2 && tok[0] == '$' {
		return "", "Polymorphic parameter deduced at each call site and monomorphized.", true
	}

	switch kind {
	case "kw":
		switch tok {
		case "module":
			return "", "Declares the folder's module name; all .fm files in the directory share it.", true
		case "proc":
			return "", "Declares a procedure. Receives the implicit context unless marked \"contextless\" or \"c\".", true
		case "struct":
			return "", "Plain data record with Odin-compatible memory layout.", true
		case "enum":
			return "", "Closed enumeration; members can directly index fixed arrays.", true
		case "bit_set":
			return "", "Packed bitmask over a closed enum or integer range.", true
		case "union":
			return "", "Tagged union holding one variant value at a time.", true
		case "distinct":
			return "", "Defines a distinct named type with no implicit conversion from its underlying type.", true
		case "switch":
			return "", "Branches on values or union variants; dense integer switches compile to jump tables.", true
		case "when":
			return "", "Compile-time conditional branch; untaken branches are not lowered.", true
		case "defer":
			return "", "Runs at scope exit in reverse order, across every return path.", true
		case "or_return":
			return "", "Unwraps a (value, ok) call or returns the caller's zero value and false.", true
		case "do":
			return "", "Introduces a single-statement body without braces.", true
		case "where":
			return "", "Compile-time constraint guarding a polymorphic procedure.", true
		case "interface":
			return "", "Structural interface constraint: T must be a struct providing all required fields (directly or via using).", true
		case "context":
			return "", "Read-only implicit context, passed in r15 only where the call graph reads it.", true
		case "push_context":
			return "", "Overrides fields of the implicit context for the duration of this block.", true
		case "import":
			return "", "Imports a sibling folder or a named collection (\"collection:path\").", true
		case "using":
			return "", "Forwards fields of an embedded record into the enclosing scope or struct.", true
		}
	case "op":
		switch tok {
		case "::":
			return "", "Binds a compile-time constant: procedure, type, or value.", true
		case ":=":
			return "", "Declares a mutable variable with its type inferred from the right-hand side.", true
		case "->":
			return "", "Return type list; procedures can return multiple named or unnamed values.", true
		case "..<":
			return "", "Half-open integer range: starts at left bound, stops before right bound.", true
		}
	case "dir":
		switch tok {
		case "#add_context":
			return "", "Extends the program's implicit context record with a field and default value.", true
		case "#run":
			return "", "Executes arbitrary Formula code during compilation.", true
		case "#packed":
			return "", "Removes alignment padding between struct fields.", true
		case "#raw_union":
			return "", "Untagged C-style union where all fields overlap at offset 0.", true
		case "#align":
			return "", "Sets the minimum byte alignment of a record.", true
		case "#simd":
			return "", "First-class fixed-width SIMD vector type (#simd[N]T).", true
		case "#soa":
			return "", "Structure-of-arrays layout storing each field in its own contiguous array.", true
		case "#no_bounds_check":
			return "", "Disables runtime array and slice bounds checks inside the annotated block.", true
		case "#partial":
			return "", "Allows a switch over an enumeration or union to omit cases.", true
		case "#force_inline":
			return "", "Requires the compiler to inline calls to this procedure.", true
		case "#force_no_inline":
			return "", "Prevents the compiler from inlining calls to this procedure.", true
		case "#load":
			return "", "Embeds the bytes of a declared input file at compile time.", true
		case "#insert":
			return "", "Inserts generated Formula code produced at compile time.", true
		case "#code":
			return "", "Captures an AST block as a compile-time value.", true
		case "#assert":
			return "", "Fails compilation if the constant boolean condition is false.", true
		case "#config":
			return "", "Reads a compile-time configuration constant supplied by the build.", true
		}
	case "fn":
		if tok == "size_of" {
			return "", "Evaluates to the byte size of a type at compile time.", true
		}
	case "cm":
		if strings.has_prefix(tok, "// run:") {
			return "// run:", "Compiles the file, runs the procedure in memory, and asserts the return value.", true
		}
		if strings.has_prefix(tok, "// code:") {
			return "// code:", "Asserts the exact encoded x86-64 machine-code bytes of the procedure.", true
		}
		if strings.has_prefix(tok, "// error:") {
			return "// error:", "Requires compilation to fail at the exact line, column, and diagnostic message.", true
		}
	}
	return "", "", false
}

// Runs `formula tokens` on source code and renders HTML spans (and optional cross-ref links or hints).
formula_highlight_source :: proc(
	compiler_path: string,
	source: string,
	idx: ^Symbol_Index = nil,
	current_mod := "",
	add_hints := false,
	self_decl_name := "",
) -> (html: string, ok: bool) {
	if err := os.make_directory_all("build/tmp"); err != nil && err != .Exist {
		fmt.eprintfln("formula: cannot create build/tmp: %v", err)
		return "", false
	}
	tmp_path := "build/tmp/tokens_input.fm"
	if err := os.write_entire_file(tmp_path, transmute([]byte)source); err != nil {
		fmt.eprintfln("formula: cannot write %s: %v", tmp_path, err)
		return "", false
	}
	// Redirect through a file rather than a pipe: under load a pipe reader can
	// lose the tail of a fast-exiting child process's stdout.
	tok_state, out_bytes := command_to_file({compiler_path, "tokens", tmp_path}, "build/tmp/tokens_output.json") or_return
	if tok_state.exit_code != 0 {
		fmt.eprintfln("formula: formula tokens failed (exit %d):\n%s", tok_state.exit_code, string(out_bytes))
		return "", false
	}
	resp: Token_Response
	if err := json.unmarshal(out_bytes, &resp); err != nil {
		fmt.eprintfln("formula: invalid JSON from formula tokens: %v", err)
		return "", false
	}
	b := strings.builder_make()
	cursor := 0
	seen_hints := make(map[string]bool)
	tokens := resp.tokens
	for i := 0; i < len(tokens); i += 1 {
		tok := tokens[i]
		if tok.s < cursor || tok.e > len(source) || tok.e < tok.s {
			continue
		}
		if tok.s > cursor {
			strings.write_string(&b, html_escape(source[cursor:tok.s]))
		}
		raw := source[tok.s:tok.e]

		// Cross-reference `mod.Sym` when highlighting reference signatures/examples.
		if idx != nil && i + 2 < len(tokens) {
			dot := tokens[i + 1]
			sym := tokens[i + 2]
			if dot.s == tok.e && sym.s == dot.e && dot.e <= len(source) && sym.e <= len(source) && source[dot.s:dot.e] == "." {
				mod_name := raw
				sym_name := source[sym.s:sym.e]
				if target := symbol_resolve(idx, current_mod, fmt.tprintf("%s.%s", mod_name, sym_name)); target != nil {
					mod_slug, has_mod := idx.modules[mod_name]
					if has_mod {
						fmt.sbprintf(&b, `<a class="ref-link" href="../%s/">%s</a>`, mod_slug, html_escape(mod_name))
					} else {
						strings.write_string(&b, html_escape(mod_name))
					}
					strings.write_byte(&b, '.')
					emit_ref_link(&b, target, sym_name, sym.k)
					cursor = sym.e
					i += 2
					continue
				}
			}
		}

		// Cross-reference single symbol in current_mod / builtin (skip self name at start of signature).
		if idx != nil && (tok.k == "ty" || tok.k == "fn" || tok.k == "ident") {
			is_self := self_decl_name != "" && raw == self_decl_name && i == 0
			if !is_self {
				if target := symbol_resolve(idx, current_mod, raw); target != nil {
					emit_ref_link(&b, target, raw, tok.k)
					cursor = tok.e
					continue
				}
			}
		}

		cls := token_css_class(tok.k)
		if raw == "typeid" {
			cls = "tok-ty"
		}
		hint_title := ""
		hint_text := ""
		has_hint := false
		if add_hints {
			hint_title, hint_text, has_hint = formula_standard_hint(tok.k, raw)
			if has_hint {
				key := hint_title != "" ? hint_title : raw
				if seen_hints[key] {
					has_hint = false
				} else {
					seen_hints[key] = true
				}
			}
		}
		if cls != "" || has_hint {
			strings.write_string(&b, "<span")
			if cls != "" {
				fmt.sbprintf(&b, ` class="%s"`, cls)
			}
			if has_hint {
				fmt.sbprintf(&b, ` data-hint="%s"`, html_escape(hint_text))
				if hint_title != "" {
					fmt.sbprintf(&b, ` data-hint-title="%s"`, html_escape(hint_title))
				}
			}
			strings.write_byte(&b, '>')
			strings.write_string(&b, html_escape(raw))
			strings.write_string(&b, "</span>")
		} else {
			strings.write_string(&b, html_escape(raw))
		}
		cursor = tok.e
	}
	if cursor < len(source) {
		strings.write_string(&b, html_escape(source[cursor:]))
	}
	return strings.to_string(b), true
}

token_css_class :: proc(kind: string) -> string {
	switch kind {
	case "kw":
		return "tok-kw"
	case "dir":
		return "tok-dir"
	case "ty":
		return "tok-ty"
	case "fn":
		return "tok-fn"
	case "lit":
		return "tok-lit"
	case "op":
		return "tok-op"
	case "cm":
		return "tok-cm"
	}
	return ""
}

emit_ref_link :: proc(b: ^strings.Builder, target: ^Symbol_Entry, label: string, tok_kind := "") {
	cls := token_css_class(tok_kind)
	tip := target.first_sentence != "" ? target.first_sentence : target.signature
	if cls != "" {
		fmt.sbprintf(
			b,
			`<a class="ref-link %s" href="%s" data-hint="%s" data-hint-title="%s">%s</a>`,
			cls,
			target.url,
			html_escape(tip),
			html_escape(target.signature),
			html_escape(label),
		)
	} else {
		fmt.sbprintf(
			b,
			`<a class="ref-link" href="%s" data-hint="%s" data-hint-title="%s">%s</a>`,
			target.url,
			html_escape(tip),
			html_escape(target.signature),
			html_escape(label),
		)
	}
}

// Rewrites `<pre class="formula"><code>...</code></pre>` blocks in an HTML page using `formula tokens`.
site_highlight_html :: proc(compiler_path, html: string) -> (result: string, ok: bool) {
	open_tag :: `<pre class="formula"><code>`
	close_tag :: `</code></pre>`
	b := strings.builder_make()
	at := 0
	for {
		rel := strings.index(html[at:], open_tag)
		if rel < 0 {
			strings.write_string(&b, html[at:])
			break
		}
		start := at + rel
		strings.write_string(&b, html[at:start])
		body_start := start + len(open_tag)
		end_rel := strings.index(html[body_start:], close_tag)
		if end_rel < 0 {
			fmt.eprintln("formula: unclosed <pre class=\"formula\"><code> block")
			return "", false
		}
		body_end := body_start + end_rel
		raw_code := html_unescape(html[body_start:body_end])
		highlighted := formula_highlight_source(compiler_path, raw_code, nil, "", true) or_return
		strings.write_string(&b, "<pre><code>")
		strings.write_string(&b, highlighted)
		strings.write_string(&b, "</code></pre>")
		at = body_end + len(close_tag)
	}
	return strings.to_string(b), true
}

Glossary_Term :: struct {
	term:  string,
	title: string,
	hint:  string,
}

// Technical acronyms and jargon annotated with <abbr> + copyable hover tooltips in reference prose.
// Ordered longest-first when one term is a prefix of another (e.g. ABA-safe before ABA, Base64URL before Base64).
@(rodata)
DOCS_GLOSSARY_TERMS := [?]Glossary_Term{
	{"ABA-safe",      "ABA-safe (generational handle)", "Rejects stale handles whose slot was freed and reused by comparing a monotonic generation counter."},
	{"ABA",           "ABA problem",                    "A bug where a freed slot is reused at the same index, tricking a stale reference into accessing a new element."},
	{"Base64URL",     "RFC 4648 Base64URL",             "URL- and filename-safe Base64 alphabet using '-' and '_' instead of '+' and '/'."},
	{"Base64",        "RFC 4648 Base64",                "Binary-to-text encoding representing every 3 raw bytes as 4 printable ASCII characters."},
	{"IEC 61966-2-1", "IEC 61966-2-1",                  "International standard defining the sRGB color space and its piecewise electro-optical transfer function."},
	{"IEEE 754",      "IEEE 754",                       "Standard for binary floating-point representation, rounding, signed zeros, infinities, and NaN."},
	{"ISO 8601",      "ISO 8601",                       "International standard for Gregorian calendar dates, week dates, durations, and UTC offsets."},
	{"RFC 3339",      "RFC 3339",                       "Internet profile of ISO 8601 for unambiguous UTC and offset date-time timestamps."},
	{"RFC 3629",      "RFC 3629",                       "UTF-8 encoding standard forbidding overlong sequences, UTF-16 surrogates, and code points above U+10FFFF."},
	{"RFC 4648",      "RFC 4648",                       "Standard defining canonical Base16 (hex), Base32, Base64, and Base64URL encodings."},
	{"RFC 8259",      "RFC 8259",                       "JSON data interchange format specification: grammar, numbers, UTF-8 encoding, and string escapes."},
	{"RFC 9562",      "RFC 9562",                       "UUID specification including time-ordered millisecond-precision UUIDv7."},
	{"XXHash32",      "XXHash32",                       "Fast non-cryptographic 32-bit hash used for LZ4 frame header and content checksums."},
	{"BLAKE3",        "BLAKE3",                         "Fast, parallelizable cryptographic 256-bit hash function used for content addressing and verification."},
	{"FNV-1a",        "FNV-1a",                         "Fowler-Noll-Vo 1a non-cryptographic hash mixing each byte via XOR then prime multiplication."},
	{"LEB128",        "LEB128",                         "Little-Endian Base 128 variable-length integer encoding using 7 payload bits and 1 continuation bit per byte."},
	{"UUIDv7",        "UUIDv7 (RFC 9562)",              "128-bit identifier prefixed by a 48-bit Unix millisecond timestamp so IDs sort chronologically."},
	{"UTF-16",        "UTF-16",                         "Variable-width 16-bit Unicode encoding using surrogate pairs for code points above U+FFFF."},
	{"UTF-8",         "UTF-8",                          "Variable-width 1-to-4-byte Unicode encoding backward-compatible with 7-bit ASCII."},
	{"ASCII",         "ASCII",                          "7-bit character set covering bytes 0x00 through 0x7F."},
	{"OKLCH",         "OKLCH",                          "Cylindrical form of OKLab using lightness (L), chroma (C), and hue angle (H) for perceptual gradients."},
	{"OKLab",         "OKLab",                          "Perceptually uniform color space by Bjorn Ottosson where Euclidean distance matches human perception."},
	{"sRGB",          "sRGB",                           "Gamma-encoded standard RGB color space used by displays and 8-bit image formats."},
	{"WCAG",          "WCAG",                           "Web Content Accessibility Guidelines defining relative luminance and text contrast ratios."},
	{"SWAR",          "SWAR (SIMD Within A Register)",  "Bitwise parallel processing of multiple bytes inside a single general-purpose 64-bit integer register."},
	{"SIMD",          "SIMD",                           "Single Instruction, Multiple Data: executes one operation across several vector lanes simultaneously."},
	{"SSE2",          "SSE2",                           "128-bit x86-64 baseline SIMD instruction set guaranteed on every 64-bit x86 processor."},
	{"PRNG",          "PRNG",                           "Pseudo-Random Number Generator producing a deterministic sequence from an explicit seed state."},
	{"CRC32",         "CRC32",                          "32-bit Cyclic Redundancy Check (IEEE 802.3 polynomial) for detecting accidental data corruption."},
	{"ELF64",         "ELF64",                          "64-bit Executable and Linkable Format used for Linux binaries and object files."},
	{"PE32+",         "PE32+",                          "64-bit Portable Executable format used for Windows executables and UEFI applications."},
	{"POSIX",         "POSIX",                          "Portable Operating System Interface family of Unix system-call and C library standards."},
	{"UEFI",          "UEFI",                           "Unified Extensible Firmware Interface modern x86-64 boot firmware environment."},
	{"RELR",          "RELR",                           "Compact relative relocation format encoding base-address fixups in a bitmap stream."},
	{"BGRA",          "BGRA",                           "32-bit pixel layout storing Blue, Green, Red, and Alpha bytes in little-endian memory order."},
	{"AABB",          "AABB",                           "Axis-Aligned Bounding Box defined by minimum and maximum coordinates along each axis."},
	{"UBSan",         "UndefinedBehaviorSanitizer",     "Runtime instrumentation detecting shifts out of range, null dereferences, and signed overflows."},
	{"ASan",          "AddressSanitizer",               "Runtime memory error detector catching out-of-bounds accesses and use-after-free bugs."},
	{"SROA",          "Scalar Replacement of Aggregates", "Compiler optimization breaking small stack structs into independent scalar registers."},
	{"LICM",          "Loop-Invariant Code Motion",     "Compiler optimization hoisting computations that never change inside a loop before the loop."},
	{"ZII",           "Zero Is Initialization",         "Design rule where a zero-filled struct or handle is immediately valid or unambiguously empty."},
	{"LZ4",           "LZ4",                            "Fast byte-oriented lossless compression format using literal runs and backward match copies."},
	{"RLE",           "Run-Length Encoding",            "Encoding repeated byte patterns via overlapping backward copies of a short distance."},
	{"W^X",           "Write XOR Execute",              "Security policy ensuring a memory page is never simultaneously writable and executable."},
	{"ABI",           "Application Binary Interface",   "Low-level rules for calling conventions, register usage, struct layout, and syscall numbers."},
	{"FPU",           "Floating-Point Unit",            "Hardware execution unit for IEEE 754 floating-point instructions."},
	{"GDI",           "Windows GDI",                    "Win32 Graphics Device Interface used to blit software framebuffers into native windows."},
	{"X11",           "X11",                            "X Window System protocol used for native Linux window creation, events, and pixel blitting."},
	{"UTC",           "Coordinated Universal Time",     "Primary global time standard with zero offset and no daylight saving shifts."},
	{"NaN",           "Not a Number",                   "IEEE 754 sentinel value produced by undefined floating-point operations such as 0.0 / 0.0."},
	{"DLL",           "Dynamic-Link Library",           "Windows shared library imported via a PE32+ import directory table."},
	{"SSA",           "Static Single Assignment",       "Intermediate representation where every value is assigned exactly once."},
}

docs_is_term_word_byte :: proc(ch: byte) -> bool {
	return (ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z') || (ch >= '0' && ch <= '9') || ch == '_' || ch == '-'
}

// HTML-escapes plain prose and wraps recognized technical terms in <abbr data-hint="..."> tooltips.
docs_annotate_terms :: proc(text: string) -> string {
	b := strings.builder_make()
	i := 0
	for i < len(text) {
		matched := false
		if i == 0 || !docs_is_term_word_byte(text[i - 1]) {
			for entry in DOCS_GLOSSARY_TERMS {
				tlen := len(entry.term)
				if i + tlen <= len(text) && text[i:i + tlen] == entry.term {
					if i + tlen == len(text) || !docs_is_term_word_byte(text[i + tlen]) {
						esc_hint := html_escape(entry.hint)
						esc_title := html_escape(entry.title)
						esc_term := html_escape(entry.term)
						fmt.sbprintf(&b, `<abbr title="%s" data-hint="%s" data-hint-title="%s">%s</abbr>`, esc_hint, esc_hint, esc_title, esc_term)
						i += tlen
						matched = true
						break
					}
				}
			}
		}
		if !matched {
			ch := text[i]
			switch ch {
			case '&': strings.write_string(&b, "&amp;")
			case '<': strings.write_string(&b, "&lt;")
			case '>': strings.write_string(&b, "&gt;")
			case '"': strings.write_string(&b, "&quot;")
			case:     strings.write_byte(&b, ch)
			}
			i += 1
		}
	}
	return strings.to_string(b)
}

// Renders inline markdown text (backtick symbol refs -> clickable links + hover tooltips,
// and recognized technical terms -> <abbr> hover tooltips).
docs_render_inline :: proc(text: string, idx: ^Symbol_Index, current_mod: string) -> string {
	b := strings.builder_make()
	at := 0
	for at < len(text) {
		rel := strings.index_byte(text[at:], '`')
		if rel < 0 {
			strings.write_string(&b, docs_annotate_terms(text[at:]))
			break
		}
		tick := at + rel
		strings.write_string(&b, docs_annotate_terms(text[at:tick]))
		end_rel := strings.index_byte(text[tick + 1:], '`')
		if end_rel < 0 {
			strings.write_string(&b, docs_annotate_terms(text[tick:]))
			break
		}
		code_end := tick + 1 + end_rel
		code := text[tick + 1:code_end]
		if target := symbol_resolve(idx, current_mod, code); target != nil {
			tip := target.first_sentence != "" ? target.first_sentence : target.signature
			fmt.sbprintf(
				&b,
				`<a class="ref-link" href="%s" data-hint="%s" data-hint-title="%s"><code>%s</code></a>`,
				target.url,
				html_escape(tip),
				html_escape(target.signature),
				html_escape(code),
			)
		} else {
			fmt.sbprintf(&b, "<code>%s</code>", html_escape(code))
		}
		at = code_end + 1
	}
	return strings.to_string(b)
}

// Renders a doc comment (paragraphs + fenced ```formula code blocks) into HTML.
docs_render_markdown :: proc(compiler_path, doc: string, idx: ^Symbol_Index, current_mod: string) -> (html: string, ok: bool) {
	if strings.trim_space(doc) == "" {
		return "", true
	}
	lines := strings.split_lines(doc)
	b := strings.builder_make()
	para := strings.builder_make()
	flush_para :: proc(b, para: ^strings.Builder, idx: ^Symbol_Index, current_mod: string) {
		if strings.builder_len(para^) == 0 {
			return
		}
		fmt.sbprintf(b, "<p>%s</p>\n", docs_render_inline(strings.to_string(para^), idx, current_mod))
		strings.builder_reset(para)
	}
	i := 0
	for i < len(lines) {
		trimmed := strings.trim_space(lines[i])
		if strings.has_prefix(trimmed, "```") {
			flush_para(&b, &para, idx, current_mod)
			lang := strings.trim_space(trimmed[3:])
			i += 1
			code_b := strings.builder_make()
			for i < len(lines) && !strings.has_prefix(strings.trim_space(lines[i]), "```") {
				if strings.builder_len(code_b) > 0 {
					strings.write_byte(&code_b, '\n')
				}
				strings.write_string(&code_b, lines[i])
				i += 1
			}
			if i < len(lines) {
				i += 1
			}
			code := strings.to_string(code_b)
			if lang == "formula" {
				hl := formula_highlight_source(compiler_path, code, idx, current_mod, true) or_return
				fmt.sbprintf(&b, "<pre><code>%s</code></pre>\n", hl)
			} else {
				fmt.sbprintf(&b, "<pre><code>%s</code></pre>\n", html_escape(code))
			}
		} else if trimmed == "" {
			flush_para(&b, &para, idx, current_mod)
			i += 1
		} else {
			if strings.builder_len(para) > 0 {
				strings.write_byte(&para, ' ')
			}
			strings.write_string(&para, trimmed)
			i += 1
		}
	}
	flush_para(&b, &para, idx, current_mod)
	return strings.to_string(b), true
}

decl_kind_group :: proc(kind: string) -> int {
	switch kind {
	case "struct", "enum", "union", "bit_set", "distinct", "type":
		return 0 // Types
	case "const":
		return 1 // Constants
	case "var":
		return 2 // Variables
	case "proc", "proc_group":
		return 3 // Procedures
	case:
		return 4 // Builtins
	}
}

// Maps declaration names in mod and assigns each concrete procedure that belongs
// to a proc_group in mod to its first owning group so it renders nested inside
// that group's overload list instead of duplicating as a standalone section.
docs_group_ownership :: proc(mod: Doc_Module) -> (by_name: map[string]Doc_Decl, owned_by_group: map[string]string) {
	by_name = make(map[string]Doc_Decl, len(mod.declarations))
	for d in mod.declarations {
		by_name[d.name] = d
	}
	owned_by_group = make(map[string]string)
	for d in mod.declarations {
		if d.kind != "proc_group" {
			continue
		}
		for member_name in d.group_members {
			if member, exists := by_name[member_name]; exists && member.kind == "proc" {
				if !(member_name in owned_by_group) {
					owned_by_group[member_name] = d.name
				}
			}
		}
	}
	return by_name, owned_by_group
}

// Builds the right-sidebar "On this page" outline for a Reference module page:
// grouped by declaration kind, with every symbol in clean monospace under tree lines.
docs_render_module_outline :: proc(mod: Doc_Module) -> string {
	if len(mod.declarations) == 0 {
		return ""
	}
	_, owned_by_group := docs_group_ownership(mod)
	group_labels := [5]string{"Types", "Constants", "Variables", "Procedures", "Builtins"}
	group_ids := [5]string{"group-types", "group-constants", "group-variables", "group-procedures", "group-builtins"}
	groups: [5][dynamic]Doc_Decl
	for d in mod.declarations {
		if d.name in owned_by_group {
			continue
		}
		append(&groups[decl_kind_group(d.kind)], d)
	}
	b := strings.builder_make()
	strings.write_string(&b, "<details class=\"outline\">\n<summary>On this page</summary>\n<p class=\"outline-title\" aria-hidden=\"true\">On this page</p>\n<ul class=\"tree-lines\">\n")
	for g := 0; g < 5; g += 1 {
		if len(groups[g]) == 0 {
			continue
		}
		fmt.sbprintf(&b, "<li>\n<a class=\"outline-group\" href=\"#%s\">%s</a>\n<ul class=\"tree-lines\">\n", group_ids[g], group_labels[g])
		for d in groups[g] {
			if d.kind == "proc_group" && len(d.group_members) > 0 {
				fmt.sbprintf(
					&b,
					"<li><a class=\"outline-symbol\" href=\"#%s\"><code>%s</code><span class=\"outline-count\" title=\"%d overloads\">%d</span></a></li>\n",
					html_escape(d.name),
					html_escape(d.name),
					len(d.group_members),
					len(d.group_members),
				)
			} else {
				fmt.sbprintf(&b, "<li><a class=\"outline-symbol\" href=\"#%s\"><code>%s</code></a></li>\n", html_escape(d.name), html_escape(d.name))
			}
		}
		strings.write_string(&b, "</ul>\n</li>\n")
	}
	strings.write_string(&b, "</ul>\n</details>\n")
	return strings.to_string(b)
}

docs_render_module_body :: proc(compiler_path: string, mod: Doc_Module, idx: ^Symbol_Index) -> (html: string, ok: bool) {
	b := strings.builder_make()
	fmt.sbprintf(&b, "<h1>%s</h1>\n", html_escape(mod.path))
	mod_md := docs_render_markdown(compiler_path, mod.doc, idx, mod.module) or_return
	strings.write_string(&b, mod_md)

	by_name, owned_by_group := docs_group_ownership(mod)
	group_labels := [5]string{"Types", "Constants", "Variables", "Procedures", "Builtins"}
	group_ids := [5]string{"group-types", "group-constants", "group-variables", "group-procedures", "group-builtins"}
	groups: [5][dynamic]Doc_Decl
	for d in mod.declarations {
		if d.name in owned_by_group {
			continue
		}
		append(&groups[decl_kind_group(d.kind)], d)
	}

	// Render declarations grouped cleanly matching the right-hand outline order.
	for g := 0; g < 5; g += 1 {
		if len(groups[g]) == 0 {
			continue
		}
		fmt.sbprintf(&b, "<h2 id=\"%s\">%s</h2>\n", group_ids[g], group_labels[g])
		for d in groups[g] {
			fmt.sbprintf(&b, "<section class=\"decl\" id=\"%s\">\n", html_escape(d.name))
			strings.write_string(&b, "<div class=\"decl-head\">\n")
			fmt.sbprintf(&b, "<h3><a href=\"#%s\">%s</a></h3>\n", html_escape(d.name), html_escape(d.name))
			if d.kind == "proc_group" {
				fmt.sbprintf(&b, "<span class=\"decl-kind decl-kind-group\">proc group &middot; %d overloads</span>\n", len(d.group_members))
			} else {
				fmt.sbprintf(&b, "<span class=\"decl-kind\">%s</span>\n", html_escape(d.kind))
			}
			if d.file != "" && !strings.has_prefix(d.file, "base:") {
				fmt.sbprintf(&b, "<a class=\"decl-src\" href=\"%s/%s#L%d\">%s:%d</a>\n", GITHUB_BLOB, d.file, d.line, html_escape(filepath.base(d.file)), d.line)
			}
			strings.write_string(&b, "</div>\n")

			if d.kind == "proc_group" && len(d.group_members) > 0 {
				// Group summary comes first, followed by its concrete overloads.
				if strings.trim_space(d.doc) != "" {
					dmd := docs_render_markdown(compiler_path, d.doc, idx, mod.module) or_return
					strings.write_string(&b, dmd)
				}
				group_first := doc_first_sentence(d.doc)
				strings.write_string(&b, "<div class=\"overload-list\">\n")
				for member_name in d.group_members {
					if m, exists := by_name[member_name]; exists {
						if owned_by_group[member_name] == d.name {
							fmt.sbprintf(&b, "<div class=\"overload-item\" id=\"%s\">\n", html_escape(m.name))
						} else {
							strings.write_string(&b, "<div class=\"overload-item\">\n")
						}
						strings.write_string(&b, "<div class=\"overload-head\">\n")
						fmt.sbprintf(&b, "<a class=\"overload-name\" href=\"#%s\">%s</a>\n", html_escape(m.name), html_escape(m.name))
						for attr in m.attributes {
							fmt.sbprintf(&b, "<span class=\"overload-attr\"><code>%s</code></span>\n", html_escape(attr))
						}
						if m.file != "" && !strings.has_prefix(m.file, "base:") {
							fmt.sbprintf(&b, "<a class=\"decl-src\" href=\"%s/%s#L%d\">%s:%d</a>\n", GITHUB_BLOB, m.file, m.line, html_escape(filepath.base(m.file)), m.line)
						}
						strings.write_string(&b, "</div>\n")
						overload_sig := strings.trim_prefix(m.signature, fmt.tprintf("%s :: ", m.name))
						msig_hl := formula_highlight_source(compiler_path, overload_sig, idx, mod.module, true, m.name) or_return
						fmt.sbprintf(&b, "<pre class=\"decl-sig overload-sig\"><code>%s</code></pre>\n", msig_hl)
						if strings.trim_space(m.doc) != "" && (group_first == "" || doc_first_sentence(m.doc) != group_first) {
							mmd := docs_render_markdown(compiler_path, m.doc, idx, mod.module) or_return
							fmt.sbprintf(&b, "<div class=\"overload-doc\">%s</div>\n", mmd)
						}
						strings.write_string(&b, "</div>\n")
					} else {
						fmt.sbprintf(&b, "<div class=\"overload-item\"><div class=\"overload-head\"><code>%s</code></div></div>\n", html_escape(member_name))
					}
				}
				strings.write_string(&b, "</div>\n")
			} else {
				// Highlighted signature with clickable cross-references and tooltips.
				sig_hl := formula_highlight_source(compiler_path, d.signature, idx, mod.module, true, d.name) or_return
				fmt.sbprintf(&b, "<pre class=\"decl-sig\"><code>%s</code></pre>\n", sig_hl)

				// Metadata line (layout, interfaces, where clauses, attributes).
				meta := strings.builder_make()
				if d.kind == "struct" && !d.polymorphic {
					fmt.sbprintf(&meta, "Size: %d bytes, alignment: %d bytes", d.size, d.align)
					if d.packed {
						strings.write_string(&meta, ", #packed")
					}
					if d.raw_union {
						strings.write_string(&meta, ", #raw_union")
					}
				} else if d.kind == "enum" && d.backing != "" {
					fmt.sbprintf(&meta, "Backing type: <code>%s</code> (%d bytes)", html_escape(d.backing), d.size)
				} else if d.kind == "union" && !d.polymorphic && d.size > 0 {
					fmt.sbprintf(&meta, "Size: %d bytes, alignment: %d bytes", d.size, d.align)
				}
				for iface in d.interfaces {
					if strings.builder_len(meta) > 0 {
						strings.write_string(&meta, " &middot; ")
					}
					fmt.sbprintf(&meta, "Constraint: <code>$%s/interface %s</code>", html_escape(iface.param), html_escape(iface.iface))
				}
				for wc in d.where_clauses {
					if strings.builder_len(meta) > 0 {
						strings.write_string(&meta, " &middot; ")
					}
					fmt.sbprintf(&meta, "<code>where %s</code>", html_escape(wc))
				}
				for attr in d.attributes {
					if strings.builder_len(meta) > 0 {
						strings.write_string(&meta, " &middot; ")
					}
					fmt.sbprintf(&meta, "<code>%s</code>", html_escape(attr))
				}
				if strings.builder_len(meta) > 0 {
					fmt.sbprintf(&b, "<p class=\"decl-meta\">%s</p>\n", strings.to_string(meta))
				}

				// Doc comment.
				if strings.trim_space(d.doc) != "" {
					dmd := docs_render_markdown(compiler_path, d.doc, idx, mod.module) or_return
					strings.write_string(&b, dmd)
				}
			}

			// Struct field layout table.
			if d.kind == "struct" && len(d.fields) > 0 {
				strings.write_string(&b, "<div class=\"table-wrap\"><table><thead><tr><th>Field</th><th>Type</th>")
				if !d.polymorphic {
					strings.write_string(&b, "<th class=\"num\">Offset</th><th class=\"num\">Size</th>")
				}
				strings.write_string(&b, "<th>Notes</th></tr></thead><tbody>\n")
				for f in d.fields {
					type_hl := formula_highlight_source(compiler_path, f.type, idx, mod.module, true) or_return
					name_prefix := f.is_using ? "using " : ""
					fmt.sbprintf(&b, "<tr><td><code>%s%s</code></td><td><code>%s</code></td>", name_prefix, html_escape(f.name), type_hl)
					if !d.polymorphic {
						fmt.sbprintf(&b, "<td class=\"num\">%d</td><td class=\"num\">%d</td>", f.offset, f.size)
					}
					fmt.sbprintf(&b, "<td>%s</td></tr>\n", docs_render_inline(f.doc, idx, mod.module))
				}
				strings.write_string(&b, "</tbody></table></div>\n")
			}

			// Enum members table.
			if d.kind == "enum" && len(d.members) > 0 {
				strings.write_string(&b, "<div class=\"table-wrap\"><table><thead><tr><th>Member</th><th class=\"num\">Value</th><th>Notes</th></tr></thead><tbody>\n")
				for m in d.members {
					fmt.sbprintf(&b, "<tr><td><code>%s</code></td><td class=\"num\">%d</td><td>%s</td></tr>\n", html_escape(m.name), m.value, docs_render_inline(m.doc, idx, mod.module))
				}
				strings.write_string(&b, "</tbody></table></div>\n")
			}

			// Union variants table.
			if d.kind == "union" && len(d.variants) > 0 {
				strings.write_string(&b, "<div class=\"table-wrap\"><table><thead><tr><th>Variant</th><th>Notes</th></tr></thead><tbody>\n")
				for v in d.variants {
					v_hl := formula_highlight_source(compiler_path, v.type, idx, mod.module, true) or_return
					fmt.sbprintf(&b, "<tr><td><code>%s</code></td><td>%s</td></tr>\n", v_hl, docs_render_inline(v.doc, idx, mod.module))
				}
				strings.write_string(&b, "</tbody></table></div>\n")
			}

			// Reverse references ("Taken by", "Returned by", "Used in").
			qual := fmt.tprintf("%s.%s", mod.module, d.name)
			if entry, found := idx.by_qualified[qual]; found {
				emit_reverse_refs(&b, "Taken by", entry.taken_by[:])
				emit_reverse_refs(&b, "Returned by", entry.returned_by[:])
				emit_reverse_refs(&b, "Used in", entry.used_in[:])
			}
			strings.write_string(&b, "</section>\n")
		}
	}
	return strings.to_string(b), true
}

emit_reverse_refs :: proc(b: ^strings.Builder, label: string, targets: []Ref_Target) {
	if len(targets) == 0 {
		return
	}
	fmt.sbprintf(b, "<p class=\"decl-refs\"><em>%s:</em> ", label)
	for t, i in targets {
		if i > 0 {
			strings.write_string(b, ", ")
		}
		tip := t.first_sentence != "" ? t.first_sentence : t.signature
		fmt.sbprintf(
			b,
			`<a class="ref-link" href="%s" data-hint="%s" data-hint-title="%s">%s</a>`,
			t.url,
			html_escape(tip),
			html_escape(t.signature),
			html_escape(t.label),
		)
	}
	strings.write_string(b, "</p>\n")
}

// Classifies a `library/...` module into its 3 standard library layers:
// 0 = Freestanding core, 1 = Executable & system formats, 2 = Host OS.
library_module_layer :: proc(path: string) -> int {
	name := strings.trim_prefix(path, "library/")
	switch name {
	case "elf", "elf_wrapper", "pe", "module_image":
		return 1
	case "os", "linux", "modus", "socket", "threads", "windows":
		return 2
	case:
		return 0
	}
}

docs_render_ref_index_body :: proc(modules: []Doc_Module) -> (body: string, headings: []Page_Heading) {
	b := strings.builder_make()
	strings.write_string(&b, "<h1>Reference</h1>\n")
	strings.write_string(&b, "<p>Generated directly from the compiler front end (<code>formula docs</code>) and lexer (<code>formula tokens</code>). Hover any linked symbol for its signature and summary.</p>\n")

	// base: modules.
	strings.write_string(&b, "<h2 id=\"base-modules\">Built-in modules (<code>base:</code>)</h2>\n<ul class=\"note-list\">\n")
	for mod in modules {
		if !strings.has_prefix(mod.path, "base:") && !strings.has_prefix(mod.path, "library/base/") {
			continue
		}
		fmt.sbprintf(&b, "<li><a class=\"note-title\" href=\"./%s/\">%s</a>", mod.slug, html_escape(mod.path))
		fmt.sbprintf(&b, "<p class=\"note-desc\">%s</p></li>\n", docs_annotate_terms(doc_first_sentence(mod.doc)))
	}
	strings.write_string(&b, "</ul>\n")

	// library/ modules grouped into 3 clean layers.
	layer_ids := [3]string{"core-modules", "format-modules", "host-modules"}
	layer_titles := [3]string{
		"Freestanding core",
		"Executable & system formats",
		"Host OS",
	}
	layer_descs := [3]string{
		"Zero OS imports: works identically in pure <code>#run</code>, Linux, Windows, UEFI, and Modus modules.",
		"Direct x86-64 binary emitters and wrappers driven from Formula build programs with no external assembler or linker.",
		"Portable host OS layer (<code>formula:os</code>) and canonical platform ABI bindings.",
	}
	for layer in 0 ..< 3 {
		fmt.sbprintf(&b, "<h2 id=\"%s\">%s</h2>\n<p>%s</p>\n<ul class=\"note-list\">\n", layer_ids[layer], html_escape(layer_titles[layer]), layer_descs[layer])
		for mod in modules {
			if strings.has_prefix(mod.path, "base:") || strings.has_prefix(mod.path, "library/base/") {
				continue
			}
			if library_module_layer(mod.path) != layer {
				continue
			}
			label := fmt.tprintf("formula:%s", strings.trim_prefix(mod.path, "library/"))
			fmt.sbprintf(&b, "<li><a class=\"note-title\" href=\"./%s/\">%s</a>", mod.slug, html_escape(label))
			fmt.sbprintf(&b, "<p class=\"note-desc\">%s</p></li>\n", docs_annotate_terms(doc_first_sentence(mod.doc)))
		}
		strings.write_string(&b, "</ul>\n")
	}

	h := make([dynamic]Page_Heading, 0, 4)
	append(&h, Page_Heading{level = 2, id = "base-modules", title = "Built-in modules"})
	append(&h, Page_Heading{level = 2, id = "core-modules", title = "Freestanding core"})
	append(&h, Page_Heading{level = 2, id = "format-modules", title = "Executable & system formats"})
	append(&h, Page_Heading{level = 2, id = "host-modules", title = "Host OS"})
	return strings.to_string(b), h[:]
}

// Extracts all fenced ```formula code blocks from a doc comment.
docs_extract_examples :: proc(doc: string, out: ^[dynamic]string) {
	lines := strings.split_lines(doc)
	i := 0
	for i < len(lines) {
		trimmed := strings.trim_space(lines[i])
		if strings.has_prefix(trimmed, "```formula") {
			i += 1
			b := strings.builder_make()
			for i < len(lines) && !strings.has_prefix(strings.trim_space(lines[i]), "```") {
				if strings.builder_len(b) > 0 {
					strings.write_byte(&b, '\n')
				}
				strings.write_string(&b, lines[i])
				i += 1
			}
			append(out, strings.to_string(b))
		}
		i += 1
	}
}

is_ident_char :: proc(c: byte) -> bool {
	return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_'
}

is_upper_ident :: proc(s: string) -> bool {
	if len(s) < 2 || s[0] < 'A' || s[0] > 'Z' {
		return false
	}
	for i := 1; i < len(s); i += 1 {
		if !is_ident_char(s[i]) {
			return false
		}
	}
	return true
}

docs_check_inline_refs :: proc(where_label, doc: string, idx: ^Symbol_Index, current_mod: string) -> bool {
	if doc == "" {
		return true
	}
	lines := strings.split_lines(doc)
	in_fence := false
	ok := true
	for line in lines {
		trimmed := strings.trim_space(line)
		if strings.has_prefix(trimmed, "```") {
			in_fence = !in_fence
			continue
		}
		if in_fence {
			continue
		}
		at := 0
		for at < len(line) {
			rel := strings.index_byte(line[at:], '`')
			if rel < 0 {
				break
			}
			tick := at + rel
			end_rel := strings.index_byte(line[tick + 1:], '`')
			if end_rel < 0 {
				break
			}
			code := line[tick + 1:tick + 1 + end_rel]
			at = tick + 1 + end_rel + 1
			// Explicit `mod.Sym` where `mod` is a documented module must resolve.
			if dot := strings.index_byte(code, '.'); dot > 0 && dot + 1 < len(code) {
				mod_part := code[:dot]
				sym_part := code[dot + 1:]
				if _, known_mod := idx.modules[mod_part]; known_mod {
					all_ident := true
					for k := 0; k < len(sym_part); k += 1 {
						if !is_ident_char(sym_part[k]) {
							all_ident = false
						}
					}
					if all_ident && symbol_resolve(idx, current_mod, code) == nil {
						fmt.eprintfln("formula: %s: unresolved symbol reference `%s`", where_label, code)
						ok = false
					}
				}
			} else if is_upper_ident(code) && code != "Context" {
				if symbol_resolve(idx, current_mod, code) == nil {
					fmt.eprintfln("formula: %s: unresolved symbol reference `%s`", where_label, code)
					ok = false
				}
			}
		}
	}
	return ok
}

// Verifies dual-compiler JSON determinism (`docs` and `tokens`), executes all fenced
// ```formula doc examples, checks doc symbol references, and builds + link-checks the site.
docs_verify :: proc() -> bool {
	targets := docs_discover_targets() or_return
	// 1. Dual-compiler byte equality for `formula tokens` and `formula docs`.
	{
		a_state, a_out := command_to_file({"build/clang/formula", "tokens", "library/elf/elf.fm"}, "build/clang/tokens-output") or_return
		b_state, b_out := command_to_file({"build/chibicc/formula", "tokens", "library/elf/elf.fm"}, "build/chibicc/tokens-output") or_return
		if a_state.exit_code != 0 || b_state.exit_code != 0 {
			fmt.eprintln("formula: formula tokens failed")
			return false
		}
		outputs_same("library/elf/elf.fm", "tokens JSON of clang and chibicc", a_out, b_out) or_return
	}
	for target in targets {
		a_cmd: [dynamic]string
		b_cmd: [dynamic]string
		append(&a_cmd, "build/clang/formula")
		append(&b_cmd, "build/chibicc/formula")
		if os.exists(MODUS_FOLDER) {
			coll := fmt.tprintf("modus=%s/library/modus", MODUS_FOLDER)
			append(&a_cmd, "--collection", coll)
			append(&b_cmd, "--collection", coll)
		}
		append(&a_cmd, "docs", target)
		append(&b_cmd, "docs", target)
		a_state, a_out := command_to_file(a_cmd[:], "build/clang/docs-output") or_return
		b_state, b_out := command_to_file(b_cmd[:], "build/chibicc/docs-output") or_return
		if a_state.exit_code != 0 || b_state.exit_code != 0 {
			fmt.eprintfln("formula: formula docs %s failed (clang=%d, chibicc=%d)", target, a_state.exit_code, b_state.exit_code)
			return false
		}
		outputs_same(target, "docs JSON of clang and chibicc", a_out, b_out) or_return
	}

	// 2. Collect modules and check symbol references + run all fenced ```formula doc examples.
	modules := docs_collect_modules("build/clang/formula") or_return
	idx := docs_build_index(modules)
	if err := os.make_directory_all("build/tmp"); err != nil && err != .Exist {
		fmt.eprintfln("formula: cannot create build/tmp: %v", err)
		return false
	}
	example_count := 0
	for mod in modules {
		docs_check_inline_refs(mod.path, mod.doc, &idx, mod.module) or_return
		examples: [dynamic]string
		docs_extract_examples(mod.doc, &examples)
		for d in mod.declarations {
			label := fmt.tprintf("%s.%s", mod.path, d.name)
			docs_check_inline_refs(label, d.doc, &idx, mod.module) or_return
			docs_extract_examples(d.doc, &examples)
			for f in d.fields {
				docs_check_inline_refs(fmt.tprintf("%s.%s", label, f.name), f.doc, &idx, mod.module) or_return
			}
			for m in d.members {
				docs_check_inline_refs(fmt.tprintf("%s.%s", label, m.name), m.doc, &idx, mod.module) or_return
			}
		}
		for ex in examples {
			example_count += 1
			ex_path := fmt.tprintf("build/tmp/doc_example_%d.fm", example_count)
			src := ex
			if !strings.has_prefix(strings.trim_space(src), "module ") {
				src = fmt.tprintf("module _doc_example\n\n%s\n", src)
			}
			if err := os.write_entire_file(ex_path, transmute([]byte)src); err != nil {
				fmt.eprintfln("formula: cannot write %s: %v", ex_path, err)
				return false
			}
			cmd: [dynamic]string
			append(&cmd, "build/clang/formula")
			if os.exists(MODUS_FOLDER) {
				append(&cmd, "--collection", fmt.tprintf("modus=%s/library/modus", MODUS_FOLDER))
			}
			append(&cmd, "run", ex_path)
			run_out: []byte
			run(cmd[:], &run_out) or_return
		}
	}
	if example_count == 0 {
		fmt.eprintln("formula: expected at least one runnable ```formula doc example")
		return false
	}
	// Run every fenced ```formula example in site/SKILL.md so the agent skill stays compiler-verified.
	if skill_raw, skill_err := os.read_entire_file("site/SKILL.md", context.allocator); skill_err == nil {
		skill_examples: [dynamic]string
		docs_extract_examples(string(skill_raw), &skill_examples)
		if len(skill_examples) == 0 {
			fmt.eprintln("formula: expected at least one runnable ```formula example in site/SKILL.md")
			return false
		}
		for ex, i in skill_examples {
			ex_path := fmt.tprintf("build/tmp/skill_example_%d.fm", i + 1)
			src := ex
			if !strings.has_prefix(strings.trim_space(src), "module ") {
				src = fmt.tprintf("module _skill_example\n\n%s\n", src)
			}
			if err := os.write_entire_file(ex_path, transmute([]byte)src); err != nil {
				fmt.eprintfln("formula: cannot write %s: %v", ex_path, err)
				return false
			}
			cmd: [dynamic]string
			append(&cmd, "build/clang/formula")
			if os.exists(MODUS_FOLDER) {
				append(&cmd, "--collection", fmt.tprintf("modus=%s/library/modus", MODUS_FOLDER))
			}
			append(&cmd, "run", ex_path)
			run_out: []byte
			run(cmd[:], &run_out) or_return
		}
	} else {
		fmt.eprintfln("formula: cannot read site/SKILL.md: %v", skill_err)
		return false
	}
	// 3. Build the full static site (syntax highlighting + reference pages + internal link check).
	site() or_return
	// Verify glossary <abbr> tooltips and clean <title> escaping were rendered into generated HTML.
	handles_html, h_err := os.read_entire_file("build/site/ref/handles/index.html", context.allocator)
	if h_err != nil {
		fmt.eprintfln("formula: cannot read generated ref/handles/index.html: %v", h_err)
		return false
	}
	if !strings.contains(string(handles_html), ">ABA-safe</abbr>") {
		fmt.eprintln("formula: expected <abbr> tooltip for ABA-safe in build/site/ref/handles/index.html")
		return false
	}
	random_html, r_err := os.read_entire_file("build/site/ref/random/index.html", context.allocator)
	if r_err != nil {
		fmt.eprintfln("formula: cannot read generated ref/random/index.html: %v", r_err)
		return false
	}
	if !strings.contains(string(random_html), ">ZII</abbr>") {
		fmt.eprintln("formula: expected <abbr> tooltip for ZII in build/site/ref/random/index.html")
		return false
	}
	sources_html, s_err := os.read_entire_file("build/site/sources/index.html", context.allocator)
	if s_err != nil {
		fmt.eprintfln("formula: cannot read generated sources/index.html: %v", s_err)
		return false
	}
	if strings.contains(string(sources_html), "&amp;amp;") {
		fmt.eprintln("formula: double-escaped &amp;amp; found in build/site/sources/index.html")
		return false
	}
	return true
}
