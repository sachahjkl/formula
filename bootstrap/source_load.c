// The loading of a compile: the root source module, then each source module
// that an import names, in the order of the first import of each.
#include "source.h"
#include "system.h"

static bool ends_with(Text text, Text suffix) {
    return text.count >= suffix.count && memcmp(text.bytes + text.count - suffix.count, suffix.bytes, suffix.count) == 0;
}

static Text path_join(Arena *arena, Text a, Text b) {
    u8 *bytes = arena_push(arena, a.count + 1 + b.count, 1);
    memcpy(bytes, a.bytes, a.count);
    bytes[a.count] = '/';
    memcpy(bytes + a.count + 1, b.bytes, b.count);
    Text result = {bytes, a.count + 1 + b.count};
    return result;
}

// The folder of a path: the part before its last '/' or '\', or ".".
static Text folder_of(Text path) {
    Text result = TEXT(".");
    for (u64 i = path.count; i > 0; i--) {
        if (path.bytes[i - 1] == '/' || path.bytes[i - 1] == '\\') {
            result = (Text){path.bytes, i - 1};
            break;
        }
    }
    return result;
}

// A path with its "." and ".." parts resolved, so one folder has one text.
static Text path_normalize(Arena *arena, Text path) {
    Text parts[256];
    u32 count = 0;
    bool has_drive = path.count >= 2 && path.bytes[1] == ':';
    bool absolute = !has_drive && path.count > 0 && (path.bytes[0] == '/' || path.bytes[0] == '\\');
    u64 start = 0;
    for (u64 i = 0; i <= path.count; i++) {
        if (i == path.count || path.bytes[i] == '/' || path.bytes[i] == '\\') {
            Text part = {path.bytes + start, i - start};
            if (part.count == 0 || text_equal(part, TEXT("."))) {
                // Nothing.
            } else if (text_equal(part, TEXT("..")) && count > (has_drive ? 1u : 0u) && !text_equal(parts[count - 1], TEXT(".."))) {
                count--;
            } else if (count < 256) {
                parts[count++] = part;
            }
            start = i + 1;
        }
    }
    u64 size = absolute ? 1 : 0;
    for (u32 i = 0; i < count; i++) size += parts[i].count + (i > 0 ? 1 : 0);
    u8 *bytes = arena_push(arena, size == 0 ? 1 : size, 1);
    u64 at = 0;
    if (absolute) bytes[at++] = '/';
    for (u32 i = 0; i < count; i++) {
        if (i > 0) bytes[at++] = '/';
        memcpy(bytes + at, parts[i].bytes, parts[i].count);
        at += parts[i].count;
    }
    Text result = {bytes, at};
    if (at == 0) result = TEXT(".");
    return result;
}

static u32 module_add(Source *source, Text path, bool intrinsic) {
    u32 result = source->module_count;
    for (u32 m = 0; m < source->module_count; m++) {
        if (text_equal(source->module_paths[m], path) && source->module_intrinsic[m] == intrinsic) result = m;
    }
    if (result == source->module_count) {
        if (source->module_count == MODULE_MOST) fault_stop(__FILE__, __LINE__, "the source modules passed their bound");
        source->module_count++;
        source->module_paths[result] = path;
        source->module_names[result] = !intrinsic ? (Text){NULL, 0} : text_equal(path, TEXT("base:compiler")) ? TEXT("compiler") : TEXT("intrinsics");
        source->module_intrinsic[result] = intrinsic;
    }
    return result;
}

static bool load_file_text(Arena *arena, Source *source, Text path, Text bytes, u32 module) {
    u32 file = source_add_file(arena, source, path, bytes, module);
    bool result = lex(arena, source, file) && parse(arena, source, file);
    return result;
}

// A file read and added to the source, not lexed yet.
static bool file_add(Arena *arena, Source *source, Text path, u32 module) {
    Text bytes;
    bool result = system_file_read(arena, path, &bytes);
    if (!result) {
        Output *out = source->diagnostics;
        output_c(out, "formula: cannot read the file ");
        output_text(out, path);
        output_c(out, "\n");
        source->error_count++;
    } else {
        source_add_file(arena, source, path, bytes, module);
    }
    return result;
}

static bool load_file(Arena *arena, Source *source, Text path, u32 module) {
    Text bytes;
    bool result = system_file_read(arena, path, &bytes);
    if (!result) {
        Output *out = source->diagnostics;
        output_c(out, "formula: cannot read the file ");
        output_text(out, path);
        output_c(out, "\n");
        source->error_count++;
    } else {
        u32 file = source_add_file(arena, source, path, bytes, module);
        result = lex(arena, source, file) && parse(arena, source, file);
    }
    return result;
}

// The folder of the #collection with the name in the files of the root
// source module, from the folder of its file, or no text. The root module
// loads before any import, so the collections of the compile do not depend
// on the order of the loads. Two folders for one name are an error.
static Text root_collection(Arena *arena, Source *source, Text name) {
    Text result = {NULL, 0};
    for (u32 file = 0; file < source->file_count; file++) {
        if (source->file_modules[file] != 0 || source->file_roots[file] == 0) continue;
        u32 declarations = source->node_a[source->file_roots[file]];
        for (u32 i = 0; i < list_count(source, declarations); i++) {
            u32 node = list_items(source, declarations)[i];
            if (source->node_kinds[node] != NODE_COLLECTION || !text_equal(token_text(source, source->node_a[node]), name)) continue;
            Text quoted = token_text(source, source->node_tokens[node]);
            Text folder = {quoted.bytes + 1, quoted.count >= 2 ? quoted.count - 2 : 0};
            Text found;
            // A folder from the root of the system stays as it is.
            if (folder.count > 0 && folder.bytes[0] == '/') {
                found = path_normalize(arena, folder);
            } else {
                Text base = folder_of(source->file_paths[file]);
                Text joined = path_join(arena, base, folder);
                found = path_normalize(arena, joined);
            }
            if (result.bytes != NULL && !text_equal(result, found)) {
                source_error(source, source->token_starts[source->node_tokens[node]], "another #collection of the root names another folder for this collection");
            }
            if (result.bytes == NULL) result = found;
        }
    }
    return result;
}

// A #collection out of the root source module: the collections are of the
// whole compile, so only the root names them.
static bool collections_only_in_root(Source *source, u32 first_file) {
    bool result = true;
    for (u32 file = first_file; file < source->file_count; file++) {
        if (source->file_modules[file] == 0 || source->file_roots[file] == 0) continue;
        u32 declarations = source->node_a[source->file_roots[file]];
        for (u32 i = 0; i < list_count(source, declarations); i++) {
            u32 node = list_items(source, declarations)[i];
            if (source->node_kinds[node] != NODE_COLLECTION) continue;
            source_error(source, source->token_starts[source->node_tokens[node]], "#collection names a collection of the whole compile: it comes in a file of the root source module");
            result = false;
        }
    }
    return result;
}

// The path of an import, from the folder of the importing module.
static bool import_resolve(Arena *arena, Source *source, u32 file, u32 node, u32 *module) {
    Text quoted = token_text(source, source->node_tokens[node]);
    Text path = {quoted.bytes + 1, quoted.count >= 2 ? quoted.count - 2 : 0};
    bool result = true;
    u64 colon = 0;
    while (colon < path.count && path.bytes[colon] != ':') colon++;
    if (colon < path.count) {
        Text collection = {path.bytes, colon};
        Text rest = {path.bytes + colon + 1, path.count - colon - 1};
        if (text_equal(collection, TEXT("base")) && text_equal(rest, TEXT("intrinsics"))) {
            *module = module_add(source, TEXT("base:intrinsics"), true);
        } else if (text_equal(collection, TEXT("base")) && text_equal(rest, TEXT("target"))) {
            // The target of the compile: a text of the compiler, not a folder.
            *module = module_add(source, TEXT("base:target"), false);
        } else if (text_equal(collection, TEXT("base")) && text_equal(rest, TEXT("runtime"))) {
            // The memory of the host for the translated code of modus: a text of the compiler.
            *module = module_add(source, TEXT("base:runtime"), false);
        } else if (text_equal(collection, TEXT("base")) && text_equal(rest, TEXT("compiler"))) {
            // The procedures of the build program: the interpreter runs them.
            *module = module_add(source, TEXT("base:compiler"), true);
        } else {
            u32 found = COLLECTION_MOST;
            for (u32 i = 0; i < source->collections.count; i++) {
                if (text_equal(source->collections.names[i], collection)) found = i;
            }
            // The collections of the build come first; a #collection of the
            // file is the default that they replace, as --define for #config.
            Text folder = {NULL, 0};
            if (found != COLLECTION_MOST) folder = source->collections.paths[found];
            else folder = root_collection(arena, source, collection);
            if (folder.bytes == NULL) {
                source_error(source, source->token_starts[source->node_tokens[node]], "no collection has this name: give it with #collection name \"folder\" in the root, or --collection name=folder");
                result = false;
            } else {
                *module = module_add(source, path_normalize(arena, path_join(arena, folder, rest)), false);
            }
        }
    } else {
        Text base = source->module_paths[source->file_modules[file]];
        if (ends_with(base, TEXT(".fm"))) base = folder_of(base);
        *module = module_add(source, path_normalize(arena, path_join(arena, base, path)), false);
    }
    return result;
}

static bool resolve_imports(Arena *arena, Source *source, u32 first_file);

// The types of the values of the procedures of base:compiler. Their values
// are the numbers that the compiler gives, so a member keeps its number.
static const char compiler_text[] =
    "#module compiler\n"
    "\n"
    "// A workspace of the build program: workspace_create and workspace_begin give one.\n"
    "Workspace :: distinct int\n"
    "\n"
    "// What message_next gives.\n"
    "Message :: enum int { Complete = 0, Typechecked = 1, Phase = 2, Output = 3 }\n"
    "\n"
    "// The phase of a Phase message.\n"
    "Phase :: enum int { None = 0, Typechecked_All = 1, Generated_All = 2 }\n"
    "\n"
    "// What a declaration declares.\n"
    "Declaration_Kind :: enum int { Constant = 0, Variable = 1, Procedure = 2, Type = 3 }\n"
    "\n"
    "// Host operating system exposed only under --impure (Unknown in pure builds).\n"
    "Host_Os :: enum int { Unknown = 0, Linux = 1, Windows = 2 }\n"
    "HOST_OS :: Host_Os.";

// base:target: the processor, the system and the byte order of the output,
// with the members of the constants of Odin, so that the translated code of
// modus reads them unchanged (src/md/infrastructure/translator.md). The
// processor is x86-64 and the order little; --define TARGET_OS=<member>
// names the system, Linux when no define names it.
static const char target_head[] =
    "#module target\n"
    "\n"
    "Arch :: enum u8 { Unknown, amd64, i386, arm32, arm64, wasm32, wasm64p32, riscv64 }\n"
    "Os :: enum u8 { Unknown, Windows, Darwin, Linux, Essence, FreeBSD, OpenBSD, NetBSD, Haiku, WASI, JS, Orca, Freestanding, Modus }\n"
    "Endian :: enum u8 { Unknown, Little, Big }\n"
    "\n"
    "ARCH :: Arch.amd64\n"
    "ENDIAN :: Endian.Little\n"
    "OS :: Os.";

// base:runtime: heap_alloc and heap_free of Odin, for the host tests of the
// translated code of modus. The other names of base:runtime that modus uses
// are names of formula, which the translator writes
// (src/md/infrastructure/translator.md, "base:runtime").
static const char runtime_text[] =
    "#module runtime\n"
    "\n"
    "#import \"base:intrinsics\"\n"
    "#import \"base:target\"\n"
    "\n"
    "// A block of memory of the system, zero at its start, or nil when the system\n"
    "// refuses it. On Linux, each block is a mapping of its own, and its 16 bytes\n"
    "// before the block hold the size of the mapping for heap_free. On another\n"
    "// system, a call traps. zero_memory is of Odin: a new mapping is zero anyway.\n"
    "heap_alloc :: proc \"contextless\" (size: int, zero_memory := true) -> rawptr {\n"
    "\tresult: rawptr\n"
    "\t#if target.OS == .Linux {\n"
    "\t\ttotal := uintptr(size) + 16\n"
    "\t\t// mmap(nil, total, read | write, private | anonymous, -1, 0)\n"
    "\t\taddress := intrinsics.syscall(9, 0, total, 3, 0x22, ~uintptr(0), 0)\n"
    "\t\t// A failure is a negative error number, in the last page of the addresses.\n"
    "\t\tif size >= 0 && address < ~uintptr(4095) {\n"
    "\t\t\t(^uintptr)(address)^ = total\n"
    "\t\t\tresult = rawptr(address + 16)\n"
    "\t\t}\n"
    "\t} else {\n"
    "\t\tintrinsics.trap()\n"
    "\t}\n"
    "\treturn result\n"
    "}\n"
    "\n"
    "// Gives back a block of heap_alloc; nil does nothing.\n"
    "heap_free :: proc \"contextless\" (pointer: rawptr) {\n"
    "\t#if target.OS == .Linux {\n"
    "\t\tif pointer != nil {\n"
    "\t\t\tstart := uintptr(pointer) - 16\n"
    "\t\t\t// munmap(start, the size of the mapping)\n"
    "\t\t\tintrinsics.syscall(11, start, (^uintptr)(start)^)\n"
    "\t\t}\n"
    "\t} else {\n"
    "\t\tintrinsics.trap()\n"
    "\t}\n"
    "}\n";

Text target_system(const Source *source) {
    Text result = TEXT("Linux");
    const Compile_Options *options = source->options;
    for (u32 i = 0; options != NULL && i < options->define_count; i++) {
        if (text_equal(options->define_names[i], TEXT("TARGET_OS"))) result = options->define_values[i];
    }
    return result;
}

static bool target_load(Arena *arena, Source *source, u32 module) {
    static const char *const systems[] = {"Windows", "Darwin", "Linux", "Essence", "FreeBSD", "OpenBSD", "NetBSD", "Haiku", "WASI", "JS", "Orca", "Freestanding", "Modus"};
    Text system = target_system(source);
    bool known = false;
    for (u32 i = 0; i < sizeof(systems) / sizeof(systems[0]); i++) {
        if (text_equal(system, text_of_c(systems[i]))) known = true;
    }
    bool result = known;
    if (!known) {
        Output *out = source->diagnostics;
        output_c(out, "formula: --define TARGET_OS names no system of base:target: ");
        output_text(out, system);
        output_c(out, "\n");
        source->error_count++;
    } else {
        u64 head = sizeof(target_head) - 1;
        u8 *bytes = arena_push(arena, head + system.count + 1, 1);
        memcpy(bytes, target_head, head);
        memcpy(bytes + head, system.bytes, system.count);
        bytes[head + system.count] = '\n';
        Text text = {bytes, head + system.count + 1};
        result = load_file_text(arena, source, TEXT("base:target/target.fm"), text, module);
    }
    return result;
}

static bool load_module(Arena *arena, Source *source, u32 module) {
    Text path = source->module_paths[module];
    bool result = true;
    u32 first_file = source->file_count;
    if (source->module_intrinsic[module] && text_equal(path, TEXT("base:compiler"))) {
        // The procedures of the build program are a part of the compiler; the
        // types of their values are a text of the compiler. HOST_OS is Unknown
        // in pure builds so cross-platform output stays byte-identical.
        Text host = TEXT("Unknown");
        if (source->options != NULL && source->options->impure) {
#if defined(_WIN32)
            host = TEXT("Windows");
#else
            host = TEXT("Linux");
#endif
        }
        u64 head = sizeof(compiler_text) - 1;
        u8 *bytes = arena_push(arena, head + host.count + 1, 1);
        memcpy(bytes, compiler_text, head);
        memcpy(bytes + head, host.bytes, host.count);
        bytes[head + host.count] = '\n';
        Text text = {bytes, head + host.count + 1};
        result = load_file_text(arena, source, TEXT("base:compiler/compiler.fm"), text, module);
    } else if (source->module_intrinsic[module]) {
        // The intrinsics are a part of the compiler: no file.
    } else if (text_equal(path, TEXT("base:target"))) {
        result = target_load(arena, source, module);
    } else if (text_equal(path, TEXT("base:runtime"))) {
        Text text = {(const u8 *)runtime_text, sizeof(runtime_text) - 1};
        result = load_file_text(arena, source, TEXT("base:runtime/runtime.fm"), text, module);
    } else if (ends_with(path, TEXT(".fm"))) {
        // A file named alone is a source module of its own.
        result = load_file(arena, source, path, module);
    } else {
        Text *names;
        u32 count;
        Temp scratch = scratch_begin(&arena, 1);
        if (!system_folder_list(scratch.arena, path, &names, &count)) {
            Output *out = source->diagnostics;
            output_c(out, "formula: cannot read the folder of a source module: ");
            output_text(out, path);
            output_c(out, "\n");
            source->error_count++;
            result = false;
        } else {
            // The files of the folder, read in order; then one of them lexes and
            // parses as before, and two or more lex and parse on the job system.
            u32 loaded = 0;
            u32 module_first = source->file_count;
            for (u32 i = 0; i < count && result; i++) {
                if (!ends_with(names[i], TEXT(".fm"))) continue;
                Text name = {arena_push(arena, names[i].count, 1), names[i].count};
                memcpy((u8 *)name.bytes, names[i].bytes, names[i].count);
                result = file_add(arena, source, path_join(arena, path, name), module);
                loaded++;
            }
            if (result && loaded == 1) {
                result = lex(arena, source, module_first) && parse(arena, source, module_first);
            } else if (result && loaded > 1) {
                result = lex_files(arena, source, module_first, loaded) && parse_files(arena, source, module_first, loaded);
            }
            if (result && loaded == 0) {
                Output *out = source->diagnostics;
                output_c(out, "formula: the folder of a source module has no .fm file: ");
                output_text(out, path);
                output_c(out, "\n");
                source->error_count++;
                result = false;
            }
        }
        scratch_end(scratch);
    }
    result = result && resolve_imports(arena, source, first_file);
    return result;
}

// The imports of the files from the first one name more modules.
static bool resolve_imports(Arena *arena, Source *source, u32 first_file) {
    bool result = collections_only_in_root(source, first_file);
    for (u32 file = first_file; file < source->file_count && result; file++) {
        u32 declarations = source->node_a[source->file_roots[file]];
        for (u32 i = 0; i < list_count(source, declarations) && result; i++) {
            u32 node = list_items(source, declarations)[i];
            if (source->node_kinds[node] != NODE_IMPORT) continue;
            u32 target;
            result = import_resolve(arena, source, file, node, &target);
            if (result) source->node_b[node] = target + 1;
        }
    }
    return result;
}

// The declarations that each compile has, after the universe of the
// language: the types that the language names but formula writes in formula.
static const char prelude_text[] =
    "#module builtin\n"
    "\n"
    "// A value, or nothing: the union of one variant.\n"
    "Maybe :: union($T: typeid) { T }\n"
    "\n"
    "// A byte, as in Odin: another name of u8.\n"
    "byte :: u8\n"
    "\n"
    "// A place of the source: #location() and #caller_location give one.\n"
    "Source_Place :: struct { file: string, line, column: i32, procedure: string }\n"
    "\n"
    "// The parsed tree of a #code block, for #insert: a value of the compile only.\n"
    "Code :: distinct u32\n"
    "\n"
    "// The integers of little-endian and big-endian bytes.\n"
    "u16le :: distinct u16\n"
    "u32le :: distinct u32\n"
    "u64le :: distinct u64\n"
    "i16le :: distinct i16\n"
    "i32le :: distinct i32\n"
    "i64le :: distinct i64\n"
    "u16be :: distinct u16\n"
    "u32be :: distinct u32\n"
    "u64be :: distinct u64\n"
    "i16be :: distinct i16\n"
    "i32be :: distinct i32\n"
    "i64be :: distinct i64\n"
    "\n"
    "// An atomic value: accesses lower to atomic IR; plain access is refused.\n"
    "Atomic :: struct($T: typeid) { _value: T }\n"
    "\n"
    "// A failed bounds check in a procedure of the default call form: the handler\n"
    "// of the context gets the message and the place; the check traps after.\n"
    "bounds_failed :: proc(index, limit: int, slice: bool, place: Source_Place) {\n"
    "\tif context.assertion_failed == nil do return\n"
    "\ttext: [96]u8\n"
    "\tused := 0\n"
    "\tif slice {\n"
    "\t\tused = bounds_text(&text, used, \"slice bound \")\n"
    "\t} else {\n"
    "\t\tused = bounds_text(&text, used, \"index \")\n"
    "\t}\n"
    "\tused = bounds_number(&text, used, index)\n"
    "\tif slice {\n"
    "\t\tused = bounds_text(&text, used, \" is out of the bounds 0..=\")\n"
    "\t\tused = bounds_number(&text, used, limit - 1)\n"
    "\t} else {\n"
    "\t\tused = bounds_text(&text, used, \" is out of the bounds 0..<\")\n"
    "\t\tused = bounds_number(&text, used, limit)\n"
    "\t}\n"
    "\tcontext.assertion_failed(string(text[:used]), place)\n"
    "}\n"
    "\n"
    "bounds_text :: proc \"contextless\" (text: ^[96]u8, used: int, part: string) -> int {\n"
    "\tat := used\n"
    "\tfor i in 0..<len(part) {\n"
    "\t\ttext[at] = part[i]\n"
    "\t\tat += 1\n"
    "\t}\n"
    "\treturn at\n"
    "}\n"
    "\n"
    "bounds_number :: proc \"contextless\" (text: ^[96]u8, used: int, value: int) -> int {\n"
    "\tdigits: [20]u8\n"
    "\tcount := 0\n"
    "\tn := value\n"
    "\tfor {\n"
    "\t\tdigit := n % 10\n"
    "\t\tif digit < 0 do digit = -digit\n"
    "\t\tdigits[count] = u8('0' + digit)\n"
    "\t\tcount += 1\n"
    "\t\tn /= 10\n"
    "\t\tif n == 0 do break\n"
    "\t}\n"
    "\tat := used\n"
    "\tif value < 0 {\n"
    "\t\ttext[at] = '-'\n"
    "\t\tat += 1\n"
    "\t}\n"
    "\tfor count > 0 {\n"
    "\t\tcount -= 1\n"
    "\t\ttext[at] = digits[count]\n"
    "\t\tat += 1\n"
    "\t}\n"
    "\treturn at\n"
    "}\n"
    "\n";

bool source_load(Arena *arena, Source *source, Text root) {
    module_add(source, path_normalize(arena, root), false);
    bool result = true;
    for (u32 module = 0; module < source->module_count && result; module++) result = load_module(arena, source, module);
    if (result) {
        // The prelude comes after the modules of the source, so their files
        // and their nodes keep the first places.
        u32 module = module_add(source, TEXT("base:builtin"), false);
        source->prelude_module = module;
        Text text = {(const u8 *)prelude_text, sizeof(prelude_text) - 1};
        result = load_file_text(arena, source, TEXT("base:builtin/builtin.fm"), text, module);
    }
    return result && source->error_count == 0;
}

bool source_load_virtual(Arena *arena, Source *source, Text root_src) {
    u32 root = module_add(source, TEXT("_docs"), false);
    bool result = load_file_text(arena, source, TEXT("_docs/root.fm"), root_src, root);
    if (result) result = resolve_imports(arena, source, 0);
    for (u32 module = 1; module < source->module_count && result; module++) result = load_module(arena, source, module);
    if (result) {
        u32 pre = module_add(source, TEXT("base:builtin"), false);
        source->prelude_module = pre;
        Text text = {(const u8 *)prelude_text, sizeof(prelude_text) - 1};
        result = load_file_text(arena, source, TEXT("base:builtin/builtin.fm"), text, pre);
    }
    return result && source->error_count == 0;
}

static void text_append(u8 *bytes, u64 *at, Text text) {
    memcpy(bytes + *at, text.bytes, text.count);
    *at += text.count;
}

static void number_append(u8 *bytes, u64 *at, u64 value) {
    u8 digits[20];
    u32 count = 0;
    do {
        digits[count++] = (u8)('0' + value % 10);
        value /= 10;
    } while (value > 0);
    while (count > 0) bytes[(*at)++] = digits[--count];
}

u32 source_add_generated(Arena *arena, Source *source, u32 origin_offset, Text text, u32 module, bool statements) {
    u32 origin;
    u32 line;
    u32 column;
    source_place(source, origin_offset, &origin, &line, &column);
    Text origin_path = source->file_paths[origin];
    // FNV-1a on 64 bits: the name holds no counter, so two equal texts are one file.
    u64 hash = 14695981039346656037u;
    for (u64 i = 0; i < text.count; i++) hash = (hash ^ text.bytes[i]) * 1099511628211u;
    u64 size = 64 + origin_path.count + 2 * 24 + 16 + 3;
    u8 *path_bytes = arena_push(arena, size, 1);
    u64 at = 0;
    text_append(path_bytes, &at, TEXT("generated/"));
    text_append(path_bytes, &at, origin_path);
    path_bytes[at++] = '.';
    number_append(path_bytes, &at, line);
    path_bytes[at++] = '.';
    number_append(path_bytes, &at, column);
    path_bytes[at++] = '.';
    static const char hex[] = "0123456789abcdef";
    for (u32 i = 0; i < 16; i++) path_bytes[at++] = (u8)hex[(hash >> (60 - 4 * i)) & 15];
    text_append(path_bytes, &at, TEXT(".fm"));
    Text path = {path_bytes, at};
    // Line 1 names the origin; the text starts on line 2.
    u8 *content = arena_push(arena, 64 + origin_path.count + 48 + text.count, 1);
    u64 count = 0;
    text_append(content, &count, TEXT("// #insert, from "));
    text_append(content, &count, origin_path);
    content[count++] = ':';
    number_append(content, &count, line);
    content[count++] = ':';
    number_append(content, &count, column);
    content[count++] = '\n';
    text_append(content, &count, text);
    u32 file = source_add_file(arena, source, path, (Text){content, count}, module);
    u32 result = FILE_MOST;
    if (lex(arena, source, file) && parse_generated(arena, source, file, statements)) result = file;
    return result;
}

// A file that #load names: a path from the folder of the file, ".." allowed,
// as in Odin (src/md/features/metaprogramming.md, "The files of the inputs").
bool source_read_input(Arena *arena, Source *source, u32 file, Text name, Text *bytes) {
    bool result = false;
    if (name.count > 0 && name.bytes[0] != '/') {
        Text base = folder_of(source->file_paths[file]);
        Text joined = path_join(arena, base, name);
        result = system_file_read(arena, path_normalize(arena, joined), bytes);
    }
    return result;
}

u32 source_add_root_text(Arena *arena, Source *source, Text text) {
    u32 modules = source->module_count;
    u32 file = source_add_generated(arena, source, 0, text, 0, false);
    bool ok = file != FILE_MOST && resolve_imports(arena, source, file);
    // The modules that its imports name, loaded as the others.
    for (u32 module = modules; module < source->module_count && ok; module++) ok = load_module(arena, source, module);
    return ok ? file : FILE_MOST;
}
