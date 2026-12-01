// The loading of a compile: the root source module, then each source module
// that an import names, in the order of the first import of each.
#include "source.h"
#include "system.h"

static bool ends_with(Text text, Text suffix) {
    return text.count >= suffix.count && memcmp(text.bytes + text.count - suffix.count, suffix.bytes, suffix.count) == 0;
}

static Text text_join(Arena *arena, Text a, Text b) {
    u8 *bytes = arena_push(arena, a.count + 1 + b.count, 1);
    memcpy(bytes, a.bytes, a.count);
    bytes[a.count] = '/';
    memcpy(bytes + a.count + 1, b.bytes, b.count);
    Text result = {bytes, a.count + 1 + b.count};
    return result;
}

// The folder of a path: the part before its last '/', or ".".
static Text folder_of(Text path) {
    Text result = TEXT(".");
    for (u64 i = path.count; i > 0; i--) {
        if (path.bytes[i - 1] == '/') {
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
    bool absolute = path.count > 0 && path.bytes[0] == '/';
    u64 start = 0;
    for (u64 i = 0; i <= path.count; i++) {
        if (i == path.count || path.bytes[i] == '/') {
            Text part = {path.bytes + start, i - start};
            if (part.count == 0 || text_equal(part, TEXT("."))) {
                // Nothing.
            } else if (text_equal(part, TEXT("..")) && count > 0 && !text_equal(parts[count - 1], TEXT(".."))) {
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
        source->module_names[result] = intrinsic ? TEXT("intrinsics") : (Text){NULL, 0};
        source->module_intrinsic[result] = intrinsic;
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
        } else {
            u32 found = COLLECTION_MOST;
            for (u32 i = 0; i < source->collections.count; i++) {
                if (text_equal(source->collections.names[i], collection)) found = i;
            }
            if (found == COLLECTION_MOST) {
                source_error(source, source->token_starts[source->node_tokens[node]], "no collection has this name: give it with --collection name=folder");
                result = false;
            } else {
                *module = module_add(source, path_normalize(arena, text_join(arena, source->collections.paths[found], rest)), false);
            }
        }
    } else {
        Text base = source->module_paths[source->file_modules[file]];
        if (ends_with(base, TEXT(".fm"))) base = folder_of(base);
        *module = module_add(source, path_normalize(arena, text_join(arena, base, path)), false);
    }
    return result;
}

static bool load_module(Arena *arena, Source *source, u32 module) {
    Text path = source->module_paths[module];
    bool result = true;
    u32 first_file = source->file_count;
    if (source->module_intrinsic[module]) {
        // The intrinsics are a part of the compiler: no file.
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
            u32 loaded = 0;
            for (u32 i = 0; i < count && result; i++) {
                if (!ends_with(names[i], TEXT(".fm"))) continue;
                Text name = {arena_push(arena, names[i].count, 1), names[i].count};
                memcpy((u8 *)name.bytes, names[i].bytes, names[i].count);
                result = load_file(arena, source, text_join(arena, path, name), module);
                loaded++;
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
    // The imports of the new files name more modules.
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

bool source_load(Arena *arena, Source *source, Text root) {
    module_add(source, path_normalize(arena, root), false);
    bool result = true;
    for (u32 module = 0; module < source->module_count && result; module++) result = load_module(arena, source, module);
    return result && source->error_count == 0;
}
