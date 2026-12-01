// The translator from the Odin of modus to formula
// (src/md/infrastructure/translator.md). `report` counts each construct, so
// the parts of the formula language are decided by data; `convert` prints
// formula from the tree of each file.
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

// The names that formula reserves and Odin does not, and the name of each in
// a translated file: is is the test x is P (src/md/features/match.md).
RESERVED_NAMES :: [][2]string {
	{"is", "is_"},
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
		for pair in RESERVED_NAMES {
			if n.name == pair[0] {
				countf(counter, "reserved name: %s", n.name)
			}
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

// One change of the text: the bytes [start, end) become text.
Edit :: struct {
	start: int,
	end:   int,
	text:  string,
}

// The constants of the compiler of Odin and their names in base:target.
TARGET_CONSTANTS :: [][2]string {
	{"ODIN_ARCH", "ARCH"},
	{"ODIN_OS", "OS"},
	{"ODIN_ENDIAN", "ENDIAN"},
}

// The import name of base:target in a translated file: not a name of modus.
TARGET_IMPORT :: "build_target"

// The instructions of an asm procedure of one instruction, and the intrinsic
// of formula that does it with the same parameters and results.
ASM_INTRINSICS :: [][2]string {
	{"cpuid", "x86_cpuid"},
	{"xgetbv", "x86_xgetbv"},
	{"rdrand", "x86_rdrand"},
	{"rdseed", "x86_rdseed"},
}

// The import name of base:intrinsics when a file has none: not a name of modus.
INTRINSICS_IMPORT :: "formula_intrinsics"

// The names of base:runtime that are names of formula: the translator writes
// the name of formula, and base:runtime of formula holds the rest.
RUNTIME_NAMES :: [][2]string {
	{"Context", "Context"},
	{"default_context", "context_default"},
}

Converter :: struct {
	edits:           [dynamic]Edit,
	uses_target:     bool,
	source:          string,
	intrinsics_name: string, // the name of the import of base:intrinsics in the file, or ""
	uses_intrinsics: bool,   // an asm procedure became a call of an intrinsic in a file with no such import
	runtime_name:    string, // the name of the import of base:runtime in the file, or ""
	runtime_import:  ^ast.Import_Decl,
	uses_runtime:    bool,   // a name of base:runtime that formula keeps there: heap_alloc, heap_free
}

// asm(a: u32) -> (b: u32) [ ... ] { instruction }, for an instruction of
// ASM_INTRINSICS: a procedure that returns the intrinsic of its parameters.
asm_convert :: proc(converter: ^Converter, template: ^ast.Asm_Template) -> bool {
	if len(template.instructions) != 1 || template.type == nil {
		return false
	}
	instruction, is_instruction := template.instructions[0].derived.(^ast.Asm_Instruction)
	if !is_instruction || instruction.name == nil {
		return false
	}
	intrinsic := ""
	for pair in ASM_INTRINSICS {
		if instruction.name.name == pair[0] {
			intrinsic = pair[1]
		}
	}
	if intrinsic == "" {
		return false
	}
	signature := converter.source[template.type.pos.offset:template.type.end.offset]
	signature = strings.trim_prefix(strings.trim_space(signature), "asm")
	arguments := strings.builder_make()
	if template.type.params != nil {
		for field in template.type.params.list {
			for name in field.names {
				if strings.builder_len(arguments) > 0 {
					strings.write_string(&arguments, ", ")
				}
				strings.write_string(&arguments, expression_name(name))
			}
		}
	}
	prefix := converter.intrinsics_name
	if prefix == "" {
		prefix = INTRINSICS_IMPORT
		converter.uses_intrinsics = true
	}
	text := fmt.aprintf("proc \"contextless\" %s {{\n\treturn %s.%s(%s)\n}}", strings.trim_space(signature), prefix, intrinsic, strings.to_string(arguments))
	append(&converter.edits, Edit{template.pos.offset, template.end.offset, text})
	return true
}

convert_visit :: proc(visitor: ^ast.Visitor, node: ^ast.Node) -> ^ast.Visitor {
	if node == nil {
		return nil
	}
	converter := (^Converter)(visitor.data)
	#partial switch n in node.derived {
	case ^ast.Asm_Template:
		if asm_convert(converter, n) {
			return nil
		}
	case ^ast.Selector_Expr:
		if name, is_ident := n.expr.derived.(^ast.Ident); is_ident && n.field != nil && converter.runtime_name != "" && name.name == converter.runtime_name {
			for pair in RUNTIME_NAMES {
				if n.field.name == pair[0] {
					append(&converter.edits, Edit{n.pos.offset, n.end.offset, pair[1]})
					return nil
				}
			}
			converter.uses_runtime = true
		}
	case ^ast.Ident:
		for pair in RESERVED_NAMES {
			if n.name == pair[0] {
				append(&converter.edits, Edit{n.pos.offset, n.end.offset, pair[1]})
			}
		}
		for pair in TARGET_CONSTANTS {
			if n.name == pair[0] {
				append(&converter.edits, Edit{n.pos.offset, n.end.offset, fmt.aprintf("%s.%s", TARGET_IMPORT, pair[1])})
				converter.uses_target = true
			}
		}
	}
	return visitor
}

// The formula text of one file of Odin, or ok false when the parser refuses it.
file_convert :: proc(fullpath: string) -> (text: string, ok: bool) {
	source, error := os.read_entire_file(fullpath, context.allocator)
	if error != nil {
		fmt.eprintfln("translate: cannot read %s: %v", fullpath, error)
		os.exit(1)
	}
	file := ast.new(ast.File, tokenizer.Pos{}, tokenizer.Pos{})
	file.pkg = ast.new(ast.Package, tokenizer.Pos{}, tokenizer.Pos{})
	file.src = string(source)
	file.fullpath = fullpath
	p := parser.default_parser()
	p.err = error_ignore
	p.warn = error_ignore
	if !parser.parse_file(&p, file) || p.error_count > 0 {
		return "", false
	}
	converter: Converter
	converter.source = file.src
	for declaration in file.decls {
		if import_declaration, is_import := declaration.derived.(^ast.Import_Decl); is_import {
			name, path := import_name(import_declaration)
			if path == "base:intrinsics" {
				converter.intrinsics_name = name
			}
			if path == "base:runtime" {
				converter.runtime_name = name
				converter.runtime_import = import_declaration
			}
		}
	}
	// package name: module name.
	package_start := file.pkg_token.pos.offset
	append(&converter.edits, Edit{package_start, package_start + len("package"), "module"})
	visitor := ast.Visitor {
		visit = convert_visit,
		data  = &converter,
	}
	for declaration in file.decls {
		ast.walk(&visitor, declaration)
	}
	if converter.runtime_import != nil && !converter.uses_runtime {
		// Each name of base:runtime became a name of formula: the import goes,
		// with its line and one empty line around it.
		start := converter.runtime_import.pos.offset
		end := converter.runtime_import.end.offset
		if end < len(file.src) && file.src[end] == '\n' {
			end += 1
		}
		if start >= 2 && file.src[start - 1] == '\n' && file.src[start - 2] == '\n' && end < len(file.src) && file.src[end] == '\n' {
			end += 1
		}
		append(&converter.edits, Edit{start, end, ""})
	}
	if converter.uses_target || converter.uses_intrinsics {
		// The imports go after the line of the module.
		name_end := file.pkg_token.pos.offset + len("package")
		line_end := strings.index_byte(file.src[name_end:], '\n')
		at := line_end < 0 ? len(file.src) : name_end + line_end
		if converter.uses_target {
			append(&converter.edits, Edit{at, at, fmt.aprintf("\n\nimport %s \"base:target\"", TARGET_IMPORT)})
		}
		if converter.uses_intrinsics {
			append(&converter.edits, Edit{at, at, fmt.aprintf("\n\nimport %s \"base:intrinsics\"", INTRINSICS_IMPORT)})
		}
	}
	slice.sort_by(converter.edits[:], proc(a, b: Edit) -> bool {return a.start < b.start})
	builder := strings.builder_make()
	at := 0
	for edit in converter.edits {
		strings.write_string(&builder, file.src[at:edit.start])
		strings.write_string(&builder, edit.text)
		at = edit.end
	}
	strings.write_string(&builder, file.src[at:])
	return strings.to_string(builder), true
}

// convert: each file of src that is not a test, to the same path under the
// output folder, with .fm for .odin.
convert :: proc(root: string, output: string) {
	files: [dynamic]string
	files_collect(fmt.tprintf("%s/src", root), &files)
	refused := 0
	written := 0
	for fullpath in files {
		relative := strings.trim_prefix(strings.trim_prefix(fullpath, root), "/")
		if part, ok := part_of(relative); !ok || part != .Src {
			continue
		}
		arena: virtual.Arena
		if virtual.arena_init_growing(&arena) != nil {
			fmt.eprintln("translate: cannot reserve memory")
			os.exit(1)
		}
		context.allocator = virtual.arena_allocator(&arena)
		text, ok := file_convert(fullpath)
		if !ok {
			fmt.eprintfln("translate: the parser refused %s", relative)
			refused += 1
		} else {
			target := fmt.tprintf("%s/%s.fm", output, strings.trim_prefix(strings.trim_suffix(relative, ".odin"), "src/"))
			folder, _ := os.split_path(target)
			if error := os.make_directory_all(folder); error != nil && error != .Exist {
				fmt.eprintfln("translate: cannot make the folder %s: %v", folder, error)
				os.exit(1)
			}
			if error := os.write_entire_file(target, transmute([]u8)text); error != nil {
				fmt.eprintfln("translate: cannot write %s: %v", target, error)
				os.exit(1)
			}
			written += 1
		}
		free_all(context.temp_allocator)
		virtual.arena_destroy(&arena)
	}
	fmt.printfln("translate: %d files written, %d refused", written, refused)
	if refused > 0 {
		os.exit(1)
	}
}

main :: proc() {
	if len(os.args) == 4 && os.args[1] == "convert" {
		convert(strings.trim_right(os.args[2], "/"), strings.trim_right(os.args[3], "/"))
		return
	}
	if len(os.args) != 3 || os.args[1] != "report" {
		fmt.eprintln("usage: translate report <root of modus>")
		fmt.eprintln("       translate convert <root of modus> <output folder>")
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
