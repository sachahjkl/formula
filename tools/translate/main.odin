// The report of the translator: it counts each construct of the Odin of modus,
// so the parts of the formula language are decided by data
// (src/md/infrastructure/translator.md).
package translate

import "core:fmt"
import "core:mem/virtual"
import "core:odin/ast"
import "core:odin/parser"
import "core:odin/tokenizer"
import "core:os"
import "core:reflect"
import "core:slice"
import "core:strings"

Part :: enum u8 {
	Src   = 0,
	Tests = 1,
	Tools = 2,
}

Count :: struct {
	uses:      [Part]int,
	files:     [Part]int,
	// The index + 1 of the last file that used the key: a key counts once for each file.
	last_file: [Part]int,
}

Report :: struct {
	counts:      map[string]Count,
	file_count:  [Part]int,
	line_count:  [Part]int,
	code_lines:  [Part]int,
	failed:      [dynamic]string,
}

Counter :: struct {
	report:     ^Report,
	part:       Part,
	file_index: int,
	// Import name to import path, so a selector names its source module.
	imports:    map[string]string,
}

// Identifiers that name a type or a feature that the language design decides on.
WATCHED_IDENTIFIERS :: []string {
	"context", "any", "typeid", "i128", "u128", "i128le", "u128le", "i128be", "u128be",
	"f16", "f16le", "f16be", "complex32", "complex64", "complex128",
	"quaternion64", "quaternion128", "quaternion256", "rawptr", "cstring", "cstring16",
	"string16", "rune", "uintptr", "b8", "b16", "b32", "b64",
}

// Built-in procedures of Odin.
BUILTIN_PROCEDURES :: []string {
	"len", "cap", "size_of", "align_of", "offset_of", "offset_of_by_string", "type_of",
	"type_info_of", "typeid_of", "swizzle", "complex", "quaternion", "real", "imag", "jmag",
	"kmag", "conj", "expand_values", "compress_values", "min", "max", "abs", "clamp",
	"soa_zip", "soa_unzip", "raw_data", "make", "new", "new_clone", "delete", "free",
	"free_all", "append", "append_elems", "append_elem", "append_string", "inject_at",
	"assign_at", "clear", "reserve", "resize", "shrink", "copy", "copy_slice", "copy_from_string",
	"unordered_remove", "ordered_remove", "pop", "pop_safe", "pop_front", "remove_range",
	"assert", "panic", "unimplemented", "unreachable", "card", "container_of",
	"init_global_temporary_allocator", "make_slice", "make_dynamic_array", "make_map",
	"delete_key", "map_insert", "map_upsert", "map_entry", "default_allocator",
}

part_of :: proc(relative: string) -> (part: Part, ok: bool) {
	if strings.has_suffix(relative, "_test.odin") {
		return .Tests, true
	}
	if strings.has_prefix(relative, "tools/") {
		return .Tools, true
	}
	if strings.has_prefix(relative, "src/") {
		return .Src, true
	}
	return .Src, false
}

// Each .odin file under the folder, in the order of the paths.
files_collect :: proc(folder: string, files: ^[dynamic]string) {
	entries, error := os.read_all_directory_by_path(folder, context.allocator)
	if error != nil {
		fmt.eprintfln("translate: cannot read the folder %s: %v", folder, error)
		os.exit(1)
	}
	slice.sort_by(entries, proc(a, b: os.File_Info) -> bool {return a.name < b.name})
	for entry in entries {
		switch entry.type {
		case .Directory:
			if entry.name == "build" || strings.has_prefix(entry.name, ".") {
				continue
			}
			files_collect(entry.fullpath, files)
		case .Regular:
			if strings.has_suffix(entry.name, ".odin") {
				append(files, strings.clone(entry.fullpath))
			}
		case .Undetermined, .Symlink, .Named_Pipe, .Socket, .Block_Device, .Character_Device:
		}
	}
}

count :: proc(counter: ^Counter, key: string) {
	report := counter.report
	entry, found := &report.counts[key]
	if !found {
		// The keys outlive the arena of the file.
		owned := strings.clone(key, report.counts.allocator)
		report.counts[owned] = {}
		entry = &report.counts[owned]
	}
	entry.uses[counter.part] += 1
	if entry.last_file[counter.part] != counter.file_index + 1 {
		entry.last_file[counter.part] = counter.file_index + 1
		entry.files[counter.part] += 1
	}
}

countf :: proc(counter: ^Counter, format: string, args: ..any) {
	count(counter, fmt.tprintf(format, ..args))
}

expression_name :: proc(expression: ^ast.Expr) -> string {
	if expression == nil {
		return ""
	}
	#partial switch e in expression.derived {
	case ^ast.Ident:
		return e.name
	case ^ast.Field_Value:
		return expression_name(e.field)
	case ^ast.Call_Expr:
		return expression_name(e.expr)
	}
	return ""
}

visit :: proc(visitor: ^ast.Visitor, node: ^ast.Node) -> ^ast.Visitor {
	if node == nil {
		return nil
	}
	counter := (^Counter)(visitor.data)
	variant := fmt.tprint(reflect.union_variant_typeid(node.derived))
	countf(counter, "node: %s", strings.trim_prefix(variant, "^ast."))

	#partial switch n in node.derived {
	case ^ast.Ident:
		if slice.contains(WATCHED_IDENTIFIERS, n.name) {
			countf(counter, "identifier: %s", n.name)
		}
	case ^ast.Basic_Directive:
		countf(counter, "directive: #%s", n.name)
	case ^ast.Tag_Expr:
		countf(counter, "directive: #%s", n.name)
	case ^ast.Tag_Stmt:
		countf(counter, "directive: #%s", n.name)
	case ^ast.Proc_Lit:
		switch n.inlining {
		case .None:
		case .Inline:
			count(counter, "procedure: #force_inline")
		case .No_Inline:
			count(counter, "procedure: #force_no_inline")
		}
		if n.tailing == .Must_Tail {
			count(counter, "procedure: #must_tail")
		}
		for tag in ast.Proc_Tag {
			if tag in n.tags {
				countf(counter, "procedure tag: %v", tag)
			}
		}
		if len(n.where_clauses) > 0 {
			count(counter, "procedure: where")
		}
	case ^ast.Proc_Type:
		switch convention in n.calling_convention {
		case string:
			countf(counter, "call form: %s", strings.trim(convention, "\""))
		case ast.Proc_Calling_Convention_Extra:
			count(counter, "call form: foreign block default")
		case nil:
			count(counter, "call form: odin (default)")
		}
		if n.generic {
			count(counter, "procedure: polymorphic")
		}
		if n.diverging {
			count(counter, "procedure: -> !")
		}
	case ^ast.Struct_Type:
		if n.poly_params != nil do count(counter, "struct: polymorphic")
		if len(n.where_clauses) > 0 do count(counter, "struct: where")
		if n.is_packed do count(counter, "struct: #packed")
		if n.is_raw_union do count(counter, "struct: #raw_union")
		if n.is_no_copy do count(counter, "struct: #no_copy")
		if n.is_all_or_none do count(counter, "struct: #all_or_none")
		if n.is_simple do count(counter, "struct: #simple")
		if n.align != nil do count(counter, "struct: #align")
		if n.min_field_align != nil do count(counter, "struct: #min_field_align")
		if n.max_field_align != nil do count(counter, "struct: #max_field_align")
	case ^ast.Union_Type:
		if n.poly_params != nil do count(counter, "union: polymorphic")
		if n.kind != .Normal do countf(counter, "union: #%v", n.kind)
		if n.align != nil do count(counter, "union: #align")
	case ^ast.Enum_Type:
		if n.base_type == nil do count(counter, "enum: no backing type")
	case ^ast.Range_Stmt:
		if n.reverse do count(counter, "for: #reverse")
	case ^ast.Field:
		for flag in ast.Field_Flag {
			if flag in n.flags {
				countf(counter, "field flag: %v", flag)
			}
		}
		if n.tag.text != "" do count(counter, "field: tag")
	case ^ast.Value_Decl:
		if n.is_using do count(counter, "declaration: using")
		for attribute in n.attributes {
			for element in attribute.elems {
				countf(counter, "attribute: @(%s)", expression_name(element))
			}
		}
	case ^ast.Import_Decl:
		path := strings.trim(n.relpath.text, "\"")
		countf(counter, "import: %s", path)
		collection, _, has_collection := strings.partition(path, ":")
		if has_collection != "" {
			countf(counter, "import collection: %s", collection)
		} else {
			count(counter, "import collection: (relative)")
		}
	case ^ast.Selector_Expr:
		if name, is_ident := n.expr.derived.(^ast.Ident); is_ident && n.field != nil {
			if name.name == "context" {
				countf(counter, "context: .%s", n.field.name)
			} else if path, imported := counter.imports[name.name]; imported {
				if path == "base:intrinsics" {
					countf(counter, "intrinsic: %s", n.field.name)
				} else if strings.has_prefix(path, "core:") || strings.has_prefix(path, "base:") {
					countf(counter, "library: %s.%s", path, n.field.name)
				}
			}
		}
	case ^ast.Call_Expr:
		if name, is_ident := n.expr.derived.(^ast.Ident); is_ident {
			if slice.contains(BUILTIN_PROCEDURES, name.name) {
				countf(counter, "builtin: %s", name.name)
			}
		}
	case ^ast.Type_Cast:
		countf(counter, "conversion: %s", n.tok.text)
	case ^ast.Binary_Expr:
		switch n.op.text {
		case "in", "not_in", "%%", "&~", "..=", "..<", "or_else":
			countf(counter, "operator: %s", n.op.text)
		}
	}
	return visitor
}

import_name :: proc(declaration: ^ast.Import_Decl) -> (name: string, path: string) {
	path = strings.trim(declaration.relpath.text, "\"")
	if declaration.name.text != "" {
		return declaration.name.text, path
	}
	name = path
	if index := strings.last_index_any(name, ":/"); index >= 0 {
		name = name[index + 1:]
	}
	return name, path
}

error_ignore :: proc(pos: tokenizer.Pos, format: string, args: ..any) {}

file_count :: proc(report: ^Report, fullpath: string, relative: string, part: Part, file_index: int) {
	arena: virtual.Arena
	if virtual.arena_init_growing(&arena) != nil {
		fmt.eprintln("translate: cannot reserve memory")
		os.exit(1)
	}
	defer virtual.arena_destroy(&arena)
	context.allocator = virtual.arena_allocator(&arena)
	defer free_all(context.temp_allocator)

	source, error := os.read_entire_file(fullpath, context.allocator)
	if error != nil {
		fmt.eprintfln("translate: cannot read %s: %v", fullpath, error)
		os.exit(1)
	}
	text := string(source)
	report.file_count[part] += 1
	for line in strings.split_lines_iterator(&text) {
		report.line_count[part] += 1
		trimmed := strings.trim_space(line)
		if trimmed != "" && !strings.has_prefix(trimmed, "//") {
			report.code_lines[part] += 1
		}
	}

	file := ast.new(ast.File, tokenizer.Pos{}, tokenizer.Pos{})
	file.pkg = ast.new(ast.Package, tokenizer.Pos{}, tokenizer.Pos{})
	file.src = string(source)
	file.fullpath = fullpath
	p := parser.default_parser()
	p.err = error_ignore
	p.warn = error_ignore
	if !parser.parse_file(&p, file) || p.error_count > 0 {
		append(&report.failed, strings.clone(relative, report.counts.allocator))
		return
	}

	counter := Counter {
		report     = report,
		part       = part,
		file_index = file_index,
	}
	for declaration in file.decls {
		if import_declaration, is_import := declaration.derived.(^ast.Import_Decl); is_import {
			name, path := import_name(import_declaration)
			counter.imports[name] = path
		}
	}
	visitor := ast.Visitor {
		visit = visit,
		data  = &counter,
	}
	ast.walk(&visitor, file)
}

report_print :: proc(report: ^Report, root: string) {
	fmt.printfln("# The report of the translator\n")
	fmt.printfln("Root: `%s`. Parts: `src` (not tests), tests (`*_test.odin` anywhere), `tools`.\n", root)
	fmt.println("| Part | Files | Lines | Code lines |")
	fmt.println("|---|---|---|---|")
	for part in Part {
		fmt.printfln("| %v | %d | %d | %d |", part, report.file_count[part], report.line_count[part], report.code_lines[part])
	}
	fmt.printfln("\nFiles that the parser refused: %d", len(report.failed))
	for path in report.failed {
		fmt.printfln("- `%s`", path)
	}
	keys := make([dynamic]string)
	for key in report.counts {
		append(&keys, key)
	}
	slice.sort(keys[:])
	fmt.println("\n| Construct | src uses | src files | tests uses | tests files | tools uses | tools files |")
	fmt.println("|---|---|---|---|---|---|---|")
	for key in keys {
		c := report.counts[key]
		fmt.printfln("| `%s` | %d | %d | %d | %d | %d | %d |", key,
			c.uses[.Src], c.files[.Src], c.uses[.Tests], c.files[.Tests], c.uses[.Tools], c.files[.Tools])
	}
}

main :: proc() {
	if len(os.args) != 3 || os.args[1] != "report" {
		fmt.eprintln("usage: translate report <root of modus>")
		os.exit(2)
	}
	root := strings.trim_right(os.args[2], "/")
	files: [dynamic]string
	for folder in ([]string{"src", "tools"}) {
		files_collect(fmt.tprintf("%s/%s", root, folder), &files)
	}
	report: Report
	report.counts = make(map[string]Count)
	for fullpath, index in files {
		relative := strings.trim_prefix(fullpath, root)
		relative = strings.trim_prefix(relative, "/")
		part, ok := part_of(relative)
		if !ok {
			continue
		}
		file_count(&report, fullpath, relative, part, index)
	}
	report_print(&report, root)
}
