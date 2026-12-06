// The interpreter of compile-time code: it runs the SSA IR of the compiler,
// with the memory model of the target, in a memory of its own
// (src/md/features/metaprogramming.md, "The interpreter").
#include "checker.h"
#include "data.h"
#include "ir.h"
#include "runner.h"
#include "system.h"
#include "x64_internal.h"

#define RUN_DEPTH_MOST 1024
#define RUN_STEPS_MOST ((u64)1 << 32)
#define RUN_MEMORY_MOST ((u64)1 << 32)
#define VIRTUAL_HEAP ((u64)5 << 32)
#define WORKSPACE_MOST 16

// A compile that a build program makes: its own arena and program.
#define ADDED_MOST 256

typedef struct Workspace {
    Arena arena;
    Program *program;
    bool compiled;        // a compile with code ended well
    bool checked;         // a check ended well: its declarations are readable
    Text added[ADDED_MOST]; // the texts of code_add, in their order
    u32 added_count;
    U32_Array declarations; // the entities of the root module, after a check
    // The messages: the state of the loop of message_next. The check stays
    // between the rounds (src/md/infrastructure/units.md, layer 3).
    Text root;
    u8 root_storage[4096];
    u32 state;
    u32 cursor;             // the next declaration of the wave
    u32 added_at_check;     // the texts that the check has
    u32 rounds;             // the rounds of Typechecked_All
    Compile_Options options;
    Checker *checker;
    u8 *sent;               // for each entity: a Typechecked message gave it
    u32 checked_units;      // the units that the last round checked
    i64 message_declaration;
    i64 message_phase;
    bool failed;
} Workspace;

// The states of the messages of a workspace (src/md/features/metaprogramming.md).
enum {
    MESSAGES_NONE = 0,
    MESSAGES_CHECK,         // the next message checks the root with the added texts
    MESSAGES_TYPECHECKED,   // a wave of Typechecked, then the phase Typechecked_All
    MESSAGES_TYPECHECKED_ALL,
    MESSAGES_GENERATED_ALL,
    MESSAGES_OUTPUT,
    MESSAGES_DONE,
};

// The kinds of messages and of phases that the build program reads.
enum { MESSAGE_COMPLETE = 0, MESSAGE_TYPECHECKED = 1, MESSAGE_PHASE = 2, MESSAGE_OUTPUT = 3 };
enum { PHASE_TYPECHECKED_ALL = 1, PHASE_GENERATED_ALL = 2 };
#define MESSAGE_ROUNDS_MOST 16

typedef struct Interpreter {
    Checker *checker;
    Program *program;
    Arena arena;         // the IR of the procedures, for the whole compile
    Ir **irs;            // for each procedure, its IR, or NULL before its first call
    Arena memory;        // the stack of the runs, at VIRTUAL_RUN
    Arena data;          // the copy of data that runs write, at VIRTUAL_DATA
    u64 data_copied;
    u64 context;
    u64 steps;
    u32 depth;
    const char *fault;   // NULL, or why the run stopped
    u32 fault_procedure; // where it stopped
    Arena heap;          // the memory that procedures of base:compiler give, at VIRTUAL_HEAP
    Workspace workspaces[WORKSPACE_MOST];
    u32 workspace_count;
    bool native;         // true while executing inside --impure native x86-64 #run
} Interpreter;

static void fault(Interpreter *in, const char *what, u32 procedure) {
    if (in->fault == NULL) {
        in->fault = what;
        in->fault_procedure = procedure;
    }
}

// The bytes at an address of the interpreter, or NULL after a fault.
static u8 *memory_at(Interpreter *in, u64 address, u64 size, bool write, u32 procedure) {
    Program *program = in->program;
    u8 *result = NULL;
    if (address >= VIRTUAL_RUN && address - VIRTUAL_RUN + size <= in->memory.used) {
        result = in->memory.base + (address - VIRTUAL_RUN);
    } else if (address >= VIRTUAL_RODATA && address - VIRTUAL_RODATA + size <= program->rodata.used) {
        if (write) fault(in, "a write to constant data", procedure);
        else result = program->rodata.base + (address - VIRTUAL_RODATA);
    } else if (address >= VIRTUAL_DATA && address - VIRTUAL_DATA + size <= program->data.used) {
        // The variables of the file: a copy, so a run does not change the image.
        if (in->data_copied < program->data.used) {
            u64 count = program->data.used - in->data_copied;
            u8 *to = arena_push(&in->data, count, 1);
            memcpy(to, program->data.base + in->data_copied, count);
            in->data_copied = program->data.used;
        }
        result = in->data.base + (address - VIRTUAL_DATA);
    } else if (address >= VIRTUAL_HEAP && address - VIRTUAL_HEAP + size <= in->heap.used) {
        result = in->heap.base + (address - VIRTUAL_HEAP);
    } else {
        fault(in, address < 4096 ? "a read or a write through nil" : "a read or a write outside the memory of the run", procedure);
    }
    return result;
}

// Bytes on the heap of the run, and the address of a slice of them: its
// header is on the heap too.
static u64 heap_slice(Interpreter *in, const void *bytes, u64 count, u64 element_size) {
    u8 *data = arena_push(&in->heap, count * element_size + 1, 16);
    if (bytes != NULL && count > 0) memcpy(data, bytes, count * element_size);
    u64 data_address = in->native ? (u64)data : VIRTUAL_HEAP + (u64)(data - in->heap.base);
    u64 header[2] = {data_address, count};
    u8 *at = arena_push(&in->heap, 16, 8);
    memcpy(at, header, 16);
    u64 result = in->native ? (u64)at : VIRTUAL_HEAP + (u64)(at - in->heap.base);
    return result;
}

// A string or a slice of the run: its bytes in the memory of the compiler.
static bool run_bytes(Interpreter *in, u64 header, u64 element_size, Text *bytes, u32 procedure) {
    bool result = false;
    if (in->native) {
        if (header < 4096) {
            fault(in, "a read through nil", procedure);
        } else {
            u64 data = 0;
            u64 count = 0;
            memcpy(&data, (const void *)header, 8);
            memcpy(&count, (const void *)(header + 8), 8);
            if (count > 0 && data < 4096) {
                fault(in, "a read through nil", procedure);
            } else {
                *bytes = (Text){count > 0 ? (const u8 *)data : NULL, count * element_size};
                result = true;
            }
        }
    } else {
        u8 *at = memory_at(in, header, 16, false, procedure);
        result = at != NULL;
        if (result) {
            u64 data;
            u64 count;
            memcpy(&data, at, 8);
            memcpy(&count, at + 8, 8);
            u8 *from = count > 0 ? memory_at(in, data, count * element_size, false, procedure) : NULL;
            result = count == 0 || from != NULL;
            *bytes = (Text){from, count * element_size};
        }
    }
    return result;
}

// A name inside a folder: not absolute, no "..".
static bool name_inside(Text name) {
    bool result = name.count > 0 && name.bytes[0] != '/';
    for (u64 i = 0; i + 1 < name.count && result; i++) {
        if (name.bytes[i] == '.' && name.bytes[i + 1] == '.') result = false;
    }
    return result;
}

static Text text_join(Arena *arena, Text a, Text b) {
    u8 *bytes = arena_push(arena, a.count + 1 + b.count, 1);
    memcpy(bytes, a.bytes, a.count);
    bytes[a.count] = '/';
    memcpy(bytes + a.count + 1, b.bytes, b.count);
    Text result = {bytes, a.count + 1 + b.count};
    return result;
}

static Workspace *workspace_of(Interpreter *in, i64 index, u32 procedure, bool compiled) {
    Workspace *result = NULL;
    if (index < 0 || index >= (i64)in->workspace_count) fault(in, "this workspace does not exist", procedure);
    else if (compiled && !in->workspaces[index].compiled) fault(in, "this workspace has no compiled output", procedure);
    else result = &in->workspaces[index];
    return result;
}

// The options of a compile of a workspace: those of the build (its
// collections, its defines, its release mode, its threads and schedule),
// and no output of its own.
static void workspace_options(Interpreter *in, Workspace *w, bool check_only) {
    Compile_Options options = {0};
    const Compile_Options *build = in->program->source.options;
    if (build != NULL) options = *build;
    options.output_folder = (Text){NULL, 0};
    options.collections = in->program->source.collections;
    options.added_texts = w->added;
    options.added_count = w->added_count;
    options.check_only = check_only;
    options.impure = false;
    w->options = options;
}

// The declarations of the source modules, in the order of the source.
static void workspace_declarations(Workspace *w, Checker *waits) {
    Source *s = &w->program->source;
    Entities *e = &w->program->entities;
    w->declarations = (U32_Array){0};
    for (u32 entity = 0; entity < e->count; entity++) {
        bool shown = (e->flags[entity] & ENTITY_GLOBAL) && e->nodes[entity] != 0 && e->kinds[entity] != ENTITY_MODULE &&
                     s->file_modules[file_of_node(s, e->nodes[entity])] != s->prelude_module;
        // A declaration whose text holds a wait comes in a later round.
        if (shown && waits != NULL && declaration_waits(waits, entity)) shown = false;
        if (shown) u32_array_push(&w->arena, &w->declarations, entity);
    }
}

static void workspace_release_program(Workspace *w) {
    if (w->program != NULL && (w->compiled || w->checked)) {
        source_destroy(&w->program->source);
        arena_destroy(&w->program->rodata);
        arena_destroy(&w->program->data);
    }
}

// Reclaims the previous compile's arenas before a workspace begins a new
// compile so repeated live recompiles stay flat in virtual and physical memory.
static void workspace_reset_arena(Workspace *w) {
    workspace_release_program(w);
    arena_destroy(&w->arena);
    if (!arena_create(&w->arena, (u64)1 << 36)) fault_stop(__FILE__, __LINE__, "the system refused the memory of a workspace");
    w->program = ARENA_PUSH_ARRAY(&w->arena, Program, 1);
    w->compiled = false;
    w->checked = false;
    w->declarations = (U32_Array){0};
    w->checker = NULL;
    w->sent = NULL;
    w->checked_units = 0;
}

// A compile of the root of the workspace with all of its added texts, from
// the sources. A check makes no code. The declarations of the root module are kept.
static bool workspace_run(Interpreter *in, Workspace *w, bool check_only) {
    if (w->compiled || w->checked) {
        w->added_count = 0;
        workspace_reset_arena(w);
    }
    workspace_options(in, w, check_only);
    bool result = compile(&w->arena, w->root, &w->options, in->program->source.diagnostics, w->program);
    w->compiled = result && !check_only;
    w->checked = result;
    w->declarations = (U32_Array){0};
    if (result) workspace_declarations(w, NULL);
    return result;
}

// The end of a round of the messages: its errors fail the workspace, with the
// diagnostics of the units that still wait; else its wave of Typechecked.
static void messages_round_end(Workspace *w) {
    Source *s = &w->program->source;
    if (w->checker != NULL) w->checked_units = w->checker->units_checked;
    if (w->checker == NULL || s->error_count > 0) {
        if (w->checker != NULL) check_fail_waits(w->checker);
        w->failed = true;
        w->state = MESSAGES_DONE;
    } else {
        workspace_declarations(w, w->checker);
        w->cursor = 0;
        w->state = MESSAGES_TYPECHECKED;
    }
}

// The next message of a workspace. One thread gives the waves in the order
// of the source: a Typechecked message for each declaration of the root
// module that no earlier round gave and whose text holds no wait, then
// Typechecked_All. Text that the build program adds before the next message
// starts a new round: its declarations and the units that wait on them
// check, and no other unit; after 16 rounds the build stops. With no text,
// the waits that remain fail the workspace; else the code, Generated_All,
// Output, Complete.
static i64 message_next(Interpreter *in, Workspace *w, u32 procedure) {
    i64 result = -1;
    while (result < 0 && in->fault == NULL) {
        switch (w->state) {
        case MESSAGES_CHECK: {
            // The first round: the sources and the texts added before it.
            if (w->compiled || w->checked) workspace_reset_arena(w);
            workspace_options(in, w, true);
            w->compiled = false;
            w->checked = true;
            w->checker = NULL;
            if (compile_load(&w->arena, w->root, &w->options, in->program->source.diagnostics, w->program)) {
                w->checker = check_begin(&w->arena, w->program, true);
                w->sent = ARENA_PUSH_ARRAY(&w->arena, u8, w->program->entities.capacity);
            }
            w->added_at_check = w->added_count;
            messages_round_end(w);
            break;
        }
        case MESSAGES_TYPECHECKED:
            if (w->cursor < w->declarations.count) {
                u32 index = w->cursor++;
                u32 entity = w->declarations.items[index];
                if (!w->sent[entity]) {
                    w->sent[entity] = 1;
                    w->message_declaration = index;
                    result = MESSAGE_TYPECHECKED;
                }
            } else {
                w->state = MESSAGES_TYPECHECKED_ALL;
                w->message_phase = PHASE_TYPECHECKED_ALL;
                result = MESSAGE_PHASE;
            }
            break;
        case MESSAGES_TYPECHECKED_ALL:
            if (w->added_count != w->added_at_check) {
                w->rounds++;
                if (w->rounds == MESSAGE_ROUNDS_MOST) {
                    fault(in, "the build program added code at 16 rounds of Typechecked_All", procedure);
                } else {
                    check_continue(w->checker, w->added + w->added_at_check, w->added_count - w->added_at_check);
                    w->added_at_check = w->added_count;
                    messages_round_end(w);
                }
            } else if (units_waiting(w->checker)) {
                // No round declares the names that the units wait on: their errors stand.
                check_fail_waits(w->checker);
                w->failed = true;
                w->state = MESSAGES_DONE;
            } else if (!check_end(w->checker) || !generate(&w->arena, w->program)) {
                w->failed = true;
                w->state = MESSAGES_DONE;
            } else {
                w->compiled = true;
                w->state = MESSAGES_GENERATED_ALL;
                w->message_phase = PHASE_GENERATED_ALL;
                result = MESSAGE_PHASE;
            }
            break;
        case MESSAGES_GENERATED_ALL:
            w->state = MESSAGES_OUTPUT;
            result = MESSAGE_OUTPUT;
            break;
        case MESSAGES_OUTPUT:
        case MESSAGES_DONE:
            w->state = MESSAGES_DONE;
            result = MESSAGE_COMPLETE;
            break;
        default:
            fault(in, "message_next comes after workspace_begin", procedure);
            break;
        }
    }
    return result < 0 ? MESSAGE_COMPLETE : result;
}

// The procedures of base:compiler. Their values are the words of the IR:
// an integer, or the address of a string or a slice.
static i64 host_call(Interpreter *in, Builtin builtin, const i64 *arguments, u32 procedure) {
    Program *outer = in->program;
    i64 result = 0;
    Text name;
    switch (builtin) {
    case BUILTIN_HOST_WORKSPACE_CREATE:
        if (in->workspace_count == WORKSPACE_MOST) {
            fault(in, "a build makes 16 workspaces at most", procedure);
        } else {
            Workspace *w = &in->workspaces[in->workspace_count];
            if (!arena_create(&w->arena, (u64)1 << 36)) fault_stop(__FILE__, __LINE__, "the system refused the memory of a workspace");
            w->program = ARENA_PUSH_ARRAY(&w->arena, Program, 1);
            result = in->workspace_count++;
        }
        break;
    case BUILTIN_HOST_WORKSPACE_COMPILE:
    case BUILTIN_HOST_WORKSPACE_CHECK:
    case BUILTIN_HOST_WORKSPACE_BEGIN: {
        Workspace *w = workspace_of(in, arguments[0], procedure, false);
        if (w != NULL && run_bytes(in, (u64)arguments[1], 1, &name, procedure)) {
            // The root is a name in the folder of the root of the build (or,
            // under --impure, any readable path on disk so tools like the
            // visualiser can target arbitrary projects).
            Text base = outer->source.module_paths[0];
            Text folder = base;
            if (base.count >= 3 && memcmp(base.bytes + base.count - 3, ".fm", 3) == 0) {
                u64 slash = base.count;
                while (slash > 0 && base.bytes[slash - 1] != '/') slash--;
                folder = slash > 0 ? (Text){base.bytes, slash - 1} : TEXT(".");
            }
            bool impure = outer->source.options != NULL && outer->source.options->impure;
            bool inside = name_inside(name);
            if (!inside && !impure) {
                fault(in, "the root of a workspace is a name inside the folder of the build", procedure);
            } else if (name.count == 0) {
                fault(in, "the root of a workspace is empty", procedure);
            } else {
                Temp root_scratch = scratch_begin(NULL, 0);
                Text resolved;
                if (!inside) {
                    resolved = name;
                } else {
                    resolved = text_join(root_scratch.arena, folder, name);
                    if (impure) {
                        Text probe_bytes;
                        Text *probe_names;
                        u32 probe_count;
                        bool joined_ok = system_file_read(root_scratch.arena, resolved, &probe_bytes) ||
                                         system_folder_list(root_scratch.arena, resolved, &probe_names, &probe_count);
                        bool direct_ok = !joined_ok &&
                                         (system_file_read(root_scratch.arena, name, &probe_bytes) ||
                                          system_folder_list(root_scratch.arena, name, &probe_names, &probe_count));
                        if (direct_ok) resolved = name;
                    }
                }
                if (resolved.count >= sizeof(w->root_storage)) {
                    scratch_end(root_scratch);
                    fault(in, "the root path of a workspace is too long", procedure);
                    break;
                }
                memcpy(w->root_storage, resolved.bytes, resolved.count);
                w->root_storage[resolved.count] = 0;
                w->root = (Text){w->root_storage, resolved.count};
                scratch_end(root_scratch);
                if (builtin == BUILTIN_HOST_WORKSPACE_BEGIN) {
                    // The messages start at the first message_next. When reusing
                    // a workspace that already ran, clear its previous additions
                    // and reclaim its arenas immediately.
                    if (w->compiled || w->checked) {
                        w->added_count = 0;
                        workspace_reset_arena(w);
                    }
                    w->added_at_check = 0;
                    w->state = MESSAGES_CHECK;
                    w->rounds = 0;
                    w->failed = false;
                    result = 1;
                } else {
                    result = workspace_run(in, w, builtin == BUILTIN_HOST_WORKSPACE_CHECK) ? 1 : 0;
                }
            }
        }
        break;
    }
    case BUILTIN_HOST_MESSAGE_NEXT: {
        Workspace *w = workspace_of(in, arguments[0], procedure, false);
        if (w != NULL) result = message_next(in, w, procedure);
        break;
    }
    case BUILTIN_HOST_MESSAGE_DECLARATION:
    case BUILTIN_HOST_MESSAGE_PHASE:
    case BUILTIN_HOST_MESSAGE_CHECKED:
    case BUILTIN_HOST_WORKSPACE_FAILED: {
        Workspace *w = workspace_of(in, arguments[0], procedure, false);
        if (w != NULL) {
            if (builtin == BUILTIN_HOST_MESSAGE_DECLARATION) result = w->message_declaration;
            else if (builtin == BUILTIN_HOST_MESSAGE_PHASE) result = w->message_phase;
            else if (builtin == BUILTIN_HOST_MESSAGE_CHECKED) result = w->checked_units;
            else result = w->failed ? 1 : 0;
        }
        break;
    }
    case BUILTIN_HOST_OUTPUT_IMAGE: {
        Workspace *w = workspace_of(in, arguments[0], procedure, true);
        if (w != NULL) result = (i64)heap_slice(in, w->program->image, w->program->image_size, 1);
        break;
    }
    case BUILTIN_HOST_OUTPUT_REBASES: {
        Workspace *w = workspace_of(in, arguments[0], procedure, true);
        if (w != NULL) result = (i64)heap_slice(in, w->program->rebases.items, w->program->rebases.count, 4);
        break;
    }
    case BUILTIN_HOST_OUTPUT_CODE_REFERENCES: {
        Workspace *w = workspace_of(in, arguments[0], procedure, true);
        if (w != NULL) result = (i64)heap_slice(in, w->program->code_references.items, w->program->code_references.count, 4);
        break;
    }
    case BUILTIN_HOST_FOREIGN_COUNT: {
        Workspace *w = workspace_of(in, arguments[0], procedure, true);
        if (w != NULL) result = (i64)w->program->foreign_procedures.count;
        break;
    }
    case BUILTIN_HOST_FOREIGN_NAME:
    case BUILTIN_HOST_FOREIGN_PLACE: {
        Workspace *w = workspace_of(in, arguments[0], procedure, true);
        if (w != NULL) {
            Program *p = w->program;
            if (arguments[1] < 0 || arguments[1] >= (i64)p->foreign_procedures.count) {
                fault(in, "this foreign procedure does not exist", procedure);
            } else {
                u32 idx = p->foreign_procedures.items[arguments[1]];
                if (builtin == BUILTIN_HOST_FOREIGN_NAME) {
                    Text pname = procedure_name(p, idx);
                    result = (i64)heap_slice(in, pname.bytes, pname.count, 1);
                } else {
                    result = (i64)p->code_starts[idx];
                }
            }
        }
        break;
    }
    case BUILTIN_HOST_PROCEDURE_IS_FOREIGN: {
        Workspace *w = workspace_of(in, arguments[0], procedure, true);
        if (w != NULL) {
            Program *p = w->program;
            if (arguments[1] < 0 || arguments[1] >= (i64)p->procedure_count) {
                fault(in, "this procedure does not exist", procedure);
            } else {
                result = p->procedure_imports[arguments[1]] ? 1 : 0;
            }
        }
        break;
    }
    case BUILTIN_HOST_PROCEDURE_PLACE: {
        Workspace *w = workspace_of(in, arguments[0], procedure, true);
        result = -1;
        if (w != NULL && run_bytes(in, (u64)arguments[1], 1, &name, procedure)) {
            Program *p = w->program;
            u32 found = procedure_find(p, name);
            // Fall back to external (no-body) declarations in imported modules so a
            // build program can bind runtime helpers (e.g. erase_secret_bytes).
            for (u32 i = 0; i < p->procedure_count && found == NO_PROCEDURE; i++) {
                if (p->procedure_imports[i] && text_equal(procedure_name(p, i), name)) found = i;
            }
            if (found != NO_PROCEDURE) result = p->code_starts[found];
        }
        break;
    }
    case BUILTIN_HOST_PROCEDURE_COUNT: {
        Workspace *w = workspace_of(in, arguments[0], procedure, true);
        if (w != NULL) result = (i64)w->program->procedure_count;
        break;
    }
    case BUILTIN_HOST_PROCEDURE_NAME:
    case BUILTIN_HOST_PROCEDURE_START:
    case BUILTIN_HOST_PROCEDURE_SIZE: {
        Workspace *w = workspace_of(in, arguments[0], procedure, true);
        if (w != NULL) {
            Program *p = w->program;
            if (arguments[1] < 0 || arguments[1] >= (i64)p->procedure_count) {
                fault(in, "this procedure does not exist", procedure);
            } else {
                u32 idx = (u32)arguments[1];
                if (builtin == BUILTIN_HOST_PROCEDURE_NAME) {
                    Text pname = procedure_name(p, idx);
                    result = (i64)heap_slice(in, pname.bytes, pname.count, 1);
                } else if (builtin == BUILTIN_HOST_PROCEDURE_START) {
                    result = (i64)p->code_starts[idx];
                } else {
                    result = (i64)(p->code_ends[idx] - p->code_starts[idx]);
                }
            }
        }
        break;
    }
    case BUILTIN_HOST_GLOBAL_PLACE: {
        Workspace *w = workspace_of(in, arguments[0], procedure, true);
        result = -1;
        if (w != NULL && run_bytes(in, (u64)arguments[1], 1, &name, procedure)) {
            Program *p = w->program;
            Entities *e = &p->entities;
            Source *s = &p->source;
            u32 found = 0;
            // Prefer the root module, then fall back to imported modules (e.g. std:sys/linux).
            for (u32 entity = 1; entity < e->count && found == 0; entity++) {
                bool in_root = e->nodes[entity] != 0 && s->file_modules[file_of_node(s, e->nodes[entity])] == 0;
                if (e->kinds[entity] == ENTITY_VARIABLE && (e->flags[entity] & ENTITY_GLOBAL) &&
                    p->global_offsets[entity] != 0 && in_root && text_equal(e->names[entity], name)) {
                    found = entity;
                }
            }
            for (u32 entity = 1; entity < e->count && found == 0; entity++) {
                if (e->kinds[entity] == ENTITY_VARIABLE && (e->flags[entity] & ENTITY_GLOBAL) &&
                    p->global_offsets[entity] != 0 && text_equal(e->names[entity], name)) {
                    found = entity;
                }
            }
            if (found != 0) {
                u64 base = (e->flags[found] & ENTITY_RODATA) ? p->rodata_start : p->data_start;
                result = (i64)(base + (p->global_offsets[found] - 1));
            }
        }
        break;
    }
    case BUILTIN_HOST_RODATA_START:
    case BUILTIN_HOST_DATA_START:
    case BUILTIN_HOST_CONTEXT_PLACE: {
        Workspace *w = workspace_of(in, arguments[0], procedure, true);
        if (w != NULL) {
            Program *p = w->program;
            if (builtin == BUILTIN_HOST_RODATA_START) result = (i64)p->rodata_start;
            else if (builtin == BUILTIN_HOST_DATA_START) result = (i64)p->data_start;
            else result = (i64)(p->rodata_start + p->context_default_offset);
        }
        break;
    }
    case BUILTIN_HOST_DECLARATION_COUNT:
    case BUILTIN_HOST_DECLARATION_NAME:
    case BUILTIN_HOST_DECLARATION_MODULE:
    case BUILTIN_HOST_DECLARATION_KIND:
    case BUILTIN_HOST_DECLARATION_TYPE:
    case BUILTIN_HOST_DECLARATION_ATTRIBUTE: {
        Workspace *w = workspace_of(in, arguments[0], procedure, false);
        if (w != NULL && !w->checked) {
            fault(in, "this workspace has no checked declarations: workspace_check first", procedure);
        } else if (w != NULL && builtin == BUILTIN_HOST_DECLARATION_COUNT) {
            result = w->declarations.count;
        } else if (w != NULL && (arguments[1] < 0 || arguments[1] >= (i64)w->declarations.count)) {
            fault(in, "this declaration does not exist", procedure);
        } else if (w != NULL) {
            Program *p = w->program;
            u32 entity = w->declarations.items[arguments[1]];
            Entities *e = &p->entities;
            if (builtin == BUILTIN_HOST_DECLARATION_NAME) {
                result = (i64)heap_slice(in, e->names[entity].bytes, e->names[entity].count, 1);
            } else if (builtin == BUILTIN_HOST_DECLARATION_MODULE) {
                Text module_name = {NULL, 0};
                if (e->nodes[entity] != 0) {
                    u32 file = file_of_node(&p->source, e->nodes[entity]);
                    module_name = p->source.module_names[p->source.file_modules[file]];
                }
                result = (i64)heap_slice(in, module_name.bytes, module_name.count, 1);
            } else if (builtin == BUILTIN_HOST_DECLARATION_KIND) {
                Entity_Kind kind = (Entity_Kind)e->kinds[entity];
                result = kind == ENTITY_CONSTANT ? 0 : kind == ENTITY_VARIABLE ? 1 : kind == ENTITY_PROCEDURE ? 2 : kind == ENTITY_TYPE ? 3 : 4;
            } else if (builtin == BUILTIN_HOST_DECLARATION_TYPE) {
                Output printed = {0};
                printed.stream = -1;
                if (e->types[entity] != TYPE_INVALID) type_print(&p->types, e->types[entity], &printed);
                result = (i64)heap_slice(in, printed.bytes, printed.count, 1);
            } else if (run_bytes(in, (u64)arguments[2], 1, &name, procedure)) {
                result = declaration_attribute(&p->source, e->nodes[entity], name) != 0 ? 1 : 0;
            }
        }
        break;
    }
    case BUILTIN_HOST_CODE_ADD: {
        Workspace *w = workspace_of(in, arguments[0], procedure, false);
        Text text;
        if (w != NULL && w->added_count == ADDED_MOST) {
            fault(in, "a workspace takes 256 texts at most", procedure);
        } else if (w != NULL && run_bytes(in, (u64)arguments[1], 1, &text, procedure)) {
            u8 *copy = arena_push(&w->arena, text.count + 1, 1);
            memcpy(copy, text.bytes, text.count);
            w->added[w->added_count++] = (Text){copy, text.count};
            result = 1;
        }
        break;
    }
    case BUILTIN_HOST_BYTES_NEW:
        if (arguments[0] < 0 || arguments[0] > ((i64)1 << 32)) fault(in, "bytes_new takes a count from 0 to 4 GiB", procedure);
        else result = (i64)heap_slice(in, NULL, (u64)arguments[0], 1);
        break;
    case BUILTIN_HOST_OUTPUT_WRITE: {
        Text bytes;
        Text folder = outer->source.output_folder;
        if (folder.count == 0) {
            fault(in, "this compile has no output folder: formula build gives one", procedure);
        } else if (run_bytes(in, (u64)arguments[0], 1, &name, procedure) && run_bytes(in, (u64)arguments[1], 1, &bytes, procedure)) {
            if (!name_inside(name)) {
                fault(in, "an output is a name inside the output folder", procedure);
            } else {
                Temp scratch = scratch_begin(NULL, 0);
                Text path = text_join(scratch.arena, folder, name);
                result = system_file_write(path, bytes, arguments[2] != 0) ? 1 : 0;
                scratch_end(scratch);
            }
        }
        break;
    }
    default:
        fault(in, "this procedure of base:compiler does not exist", procedure);
        break;
    }
    return result;
}

static i64 run_canonical(Ir_Type type, i64 value) {
    i64 result = value;
    switch (type) {
    case IR_S8: result = (i8)value; break;
    case IR_U8: result = (u8)value; break;
    case IR_S16: result = (i16)value; break;
    case IR_U16: result = (u16)value; break;
    case IR_S32: result = (i32)value; break;
    case IR_U32: case IR_F32: result = (u32)value; break;
    default: break;
    }
    return result;
}

static u64 type_size(Ir_Type type) {
    u64 result = 8;
    switch (type) {
    case IR_S8: case IR_U8: result = 1; break;
    case IR_S16: case IR_U16: result = 2; break;
    case IR_S32: case IR_U32: case IR_F32: result = 4; break;
    default: break;
    }
    return result;
}

static float bits_f32(i64 value) {
    u32 bits = (u32)value;
    float result;
    memcpy(&result, &bits, 4);
    return result;
}

static double bits_f64(i64 value) {
    double result;
    memcpy(&result, &value, 8);
    return result;
}

static i64 f32_bits(float value) {
    u32 bits;
    memcpy(&bits, &value, 4);
    return (i64)bits;
}

static i64 f64_bits(double value) {
    i64 bits;
    memcpy(&bits, &value, 8);
    return bits;
}

// cvttsd2si with a 64-bit target: toward zero, and 2^63 as the integer of a
// NaN or of a value out of range, as the processor gives.
static i64 truncate_signed(double value) {
    i64 result = (i64)((u64)1 << 63);
    if (value > -9223372036854775808.0 - 1.0 && value < 9223372036854775808.0) result = (i64)value;
    return result;
}

static i64 float_convert(Ir_Type to, Ir_Type from, u8 signs, i64 value) {
    bool source_signed = (signs & 1) != 0;
    bool target_signed = (signs & 2) != 0;
    bool from_float = ir_type_is_float(from);
    bool to_float = ir_type_is_float(to);
    i64 result = 0;
    if (from_float && to_float) {
        double x = from == IR_F32 ? (double)bits_f32(value) : bits_f64(value);
        result = to == IR_F32 ? f32_bits((float)x) : f64_bits(x);
    } else if (to_float) {
        if (!source_signed && from == IR_64) result = to == IR_F32 ? f32_bits((float)(u64)value) : f64_bits((double)(u64)value);
        else result = to == IR_F32 ? f32_bits((float)value) : f64_bits((double)value);
    } else {
        double x = from == IR_F32 ? (double)bits_f32(value) : bits_f64(value);
        if (!target_signed && to == IR_64 && x >= 9223372036854775808.0) {
            result = (i64)((u64)truncate_signed(x - 9223372036854775808.0) ^ ((u64)1 << 63));
        } else {
            result = truncate_signed(x);
        }
        result = run_canonical(to, result);
    }
    return result;
}

// The square root of the bits of a double, rounded to nearest as sqrtsd
// gives it, with no library: x = m * 2^e with e even, and the root of m * 2^54
// to one bit past the 53 of the result, then the rounding with the rest.
static u64 sqrt_bits(u64 bits) {
    u64 exponent = (bits >> 52) & 0x7FF;
    u64 fraction = bits & (((u64)1 << 52) - 1);
    u64 result = bits;
    if (exponent == 0x7FF && fraction != 0) {
        result = bits | ((u64)1 << 51);
    } else if ((bits << 1) == 0) {
        // +0 and -0 are their own roots.
    } else if ((bits >> 63) != 0) {
        result = 0xFFF8000000000000u;
    } else if (exponent == 0x7FF) {
        // +inf is its own root.
    } else {
        u64 m = exponent == 0 ? fraction : fraction | ((u64)1 << 52);
        i64 e = exponent == 0 ? -1074 : (i64)exponent - 1075;
        while (m < ((u64)1 << 52)) {
            m <<= 1;
            e--;
        }
        if ((e & 1) != 0) {
            m <<= 1;
            e--;
        }
        Int128 square = int128_shift_left(int128_from_u64(m), 54);
        u64 root = 0;
        for (u32 i = 0; i <= 54; i++) {
            u64 candidate = root | ((u64)1 << (54 - i));
            Int128 wide = int128_from_u64(candidate);
            if (int128_compare(int128_multiply(wide, wide), square, false) <= 0) root = candidate;
        }
        Int128 wide_root = int128_from_u64(root);
        bool sticky = !int128_equal(int128_multiply(wide_root, wide_root), square);
        u64 q = root >> 1;
        if ((root & 1) != 0 && (sticky || (q & 1) != 0)) q++;
        i64 scale = (e - 54) / 2 + 1;
        if (q == ((u64)1 << 53)) {
            q >>= 1;
            scale++;
        }
        result = ((u64)(scale + 52 + 1023) << 52) | (q - ((u64)1 << 52));
    }
    return result;
}

// sqrtss: the root of the double of a float, rounded to a float, is the
// rounded root of the float: a double has more than twice its bits and two.
static i64 float_sqrt(Ir_Type type, i64 value) {
    i64 result;
    if (type == IR_F32) {
        double x = (double)bits_f32(value);
        result = f32_bits((float)bits_f64((i64)sqrt_bits((u64)f64_bits(x))));
    } else {
        result = (i64)sqrt_bits((u64)value);
    }
    return result;
}

static i64 float_binary(Ir_Op op, Ir_Type type, i64 a, i64 b) {
    i64 result = 0;
    if (type == IR_F32) {
        float x = bits_f32(a);
        float y = bits_f32(b);
        float r = op == IR_ADD ? x + y : op == IR_SUBTRACT ? x - y : op == IR_MULTIPLY ? x * y : x / y;
        result = f32_bits(r);
    } else {
        double x = bits_f64(a);
        double y = bits_f64(b);
        double r = op == IR_ADD ? x + y : op == IR_SUBTRACT ? x - y : op == IR_MULTIPLY ? x * y : x / y;
        result = f64_bits(r);
    }
    return result;
}

static bool float_compare(Ir_Op op, Ir_Type type, i64 a, i64 b) {
    double x = type == IR_F32 ? (double)bits_f32(a) : bits_f64(a);
    double y = type == IR_F32 ? (double)bits_f32(b) : bits_f64(b);
    bool result = false;
    switch (op) {
    case IR_EQUAL: result = x == y; break;
    case IR_NOT_EQUAL: result = x != y; break;
    case IR_LESS: result = x < y; break;
    case IR_LESS_EQUAL: result = x <= y; break;
    case IR_GREATER: result = x > y; break;
    case IR_GREATER_EQUAL: result = x >= y; break;
    default: break;
    }
    return result;
}

static Ir *procedure_ir(Interpreter *in, u32 procedure) {
    Checker *c = in->checker;
    Program *program = in->program;
    Ir *result = in->irs[procedure];
    if (result == NULL) {
        u32 errors = program->source.error_count;
        if (!c->procedure_done[procedure]) check_body_unit(c, procedure);
        if (c->procedure_waiting[procedure]) {
            // Its body waits on a name: so does the unit of the run.
            unit_wait(c, WAIT_BODY, procedure, (Text){NULL, 0}, 0);
            fault(in, "it calls a procedure that waits on a name", procedure);
        } else if (program->procedure_imports[procedure]) {
            fault(in, "it calls a foreign procedure: compile-time host calls require --impure", procedure);
        } else if (procedure_is_asm(program, procedure)) {
            fault(in, "inline assembly cannot run at compile time", procedure);
        } else if (!c->procedure_complete[procedure]) {
            fault(in, "it calls a procedure whose check is not complete: a #run inside it", procedure);
        } else if (program->source.error_count != errors) {
            fault(in, "it calls a procedure with faults", procedure);
        } else {
            result = ARENA_PUSH_ARRAY(&in->arena, Ir, 1);
            lower(&in->arena, program, procedure, result, NULL);
            if (program->source.error_count != errors) {
                fault(in, "it calls a procedure that the compiler cannot lower yet", procedure);
                result = NULL;
            } else {
                in->irs[procedure] = result;
            }
        }
    }
    return result;
}

static void execute(Interpreter *in, Ir *ir, u32 procedure, const i64 *arguments, u32 argument_count, i64 *results, bool keep);

static void call(Interpreter *in, u32 target, const i64 *arguments, u32 count, i64 *results, u32 procedure) {
    Ir *ir = target < in->program->procedure_count ? procedure_ir(in, target) : NULL;
    if (target >= in->program->procedure_count) fault(in, "a call of an address that is no procedure", procedure);
    if (ir != NULL && in->fault == NULL) {
        if (in->depth == RUN_DEPTH_MOST) {
            fault(in, "the calls go deeper than 1024", target);
        } else {
            in->depth++;
            execute(in, ir, target, arguments, count, results, false);
            in->depth--;
        }
    }
}

// The arguments of a call. The list holds the hidden pointer of the results
// first, when the callee has one.
static u32 call_arguments(Ir *ir, i64 *values, u32 v, i64 *out) {
    u32 count = 0;
    u32 list = ir->c[v];
    for (u32 i = 0; i < ir->extra.items[list] && count < 260; i++) out[count++] = values[ir->extra.items[list + 1 + i]];
    return count;
}

// The instructions of a kernel at compile time. x86_div and x86_rep_movsb
// compute; the others need the processor of the target in its kernel mode,
// so the run stops. In the order of Builtin from BUILTIN_X86_FIRST.
static const char *const x86_faults[] = {
    "x86_in_8 at compile time: a port of the target",
    "x86_in_16 at compile time: a port of the target",
    "x86_in_32 at compile time: a port of the target",
    "x86_out_8 at compile time: a port of the target",
    "x86_out_16 at compile time: a port of the target",
    "x86_out_32 at compile time: a port of the target",
    "x86_rdmsr at compile time: a register of the target",
    "x86_wrmsr at compile time: a register of the target",
    "x86_xsetbv at compile time: a register of the target",
    "x86_read_cr at compile time: a register of the target",
    "x86_write_cr at compile time: a register of the target",
    "x86_read_dr at compile time: a register of the target",
    "x86_write_dr at compile time: a register of the target",
    "x86_cli at compile time: a flag of the target",
    "x86_sti at compile time: a flag of the target",
    "x86_stac at compile time: a flag of the target",
    "x86_clac at compile time: a flag of the target",
    "x86_invlpg at compile time: the page table of the target",
    "x86_clflush at compile time: the caches of the target",
    "x86_lidt at compile time: a register of the target",
    "x86_ltr at compile time: a register of the target",
    "x86_gs_load at compile time: the gs base of the target",
};

static void x86_run(Interpreter *in, Ir *ir, u32 v, i64 *values, i64 *more, u32 procedure) {
    Builtin builtin = (Builtin)(BUILTIN_X86_FIRST + ir->b2[v]);
    if (builtin == BUILTIN_X86_DIV) {
        // rdx:rax by the divisor, as div: the processor faults on 0 and on a
        // quotient past 64 bits, and so does the run.
        u64 divisor = (u64)values[ir->c[v]];
        Int128 dividend = {(u64)values[ir->a[v]], (u64)values[ir->b[v]]};
        if (divisor == 0) {
            fault(in, "a division by zero", procedure);
        } else if (dividend.high >= divisor) {
            fault(in, "x86_div: the quotient passes 64 bits", procedure);
        } else {
            Int128 remainder;
            Int128 quotient = int128_divide(dividend, int128_from_u64(divisor), false, &remainder);
            values[v] = (i64)quotient.low;
            more[(u64)v * 3] = (i64)remainder.low;
        }
    } else if (builtin == BUILTIN_X86_REP_MOVSB) {
        // Upward, one byte after the other: an overlap repeats bytes, as the instruction does.
        u64 destination = (u64)values[ir->a[v]];
        u64 source = (u64)values[ir->b[v]];
        u64 count = (u64)values[ir->c[v]];
        u8 *to = count != 0 ? memory_at(in, destination, count, true, procedure) : NULL;
        u8 *from = count != 0 ? memory_at(in, source, count, false, procedure) : NULL;
        if (to != NULL && from != NULL) {
            for (u64 i = 0; i < count; i++) to[i] = from[i];
        }
        values[v] = (i64)(destination + count);
        more[(u64)v * 3] = (i64)(source + count);
        more[(u64)v * 3 + 1] = 0;
    } else {
        fault(in, x86_faults[ir->b2[v]], procedure);
    }
}

// keep: the slots of the frame stay, for the value of a #run that lives in them.
static void execute(Interpreter *in, Ir *ir, u32 procedure, const i64 *arguments, u32 argument_count, i64 *results, bool keep) {
    Temp frame = temp_begin(&in->memory);
    Temp scratch = scratch_begin(NULL, 0);
    i64 *values = ARENA_PUSH_ARRAY(scratch.arena, i64, ir->count + 1);
    // The results 1 to 3 of each call, for IR_RESULT.
    i64 *more = ARENA_PUSH_ARRAY(scratch.arena, i64, (u64)ir->count * 3 + 1);
    i64 *incoming = ARENA_PUSH_ARRAY(scratch.arena, i64, ir->count + 1);
    // The values that are no instruction: constants, slots, data, procedures.
    for (u32 v = 0; v < ir->count; v++) {
        switch ((Ir_Op)ir->ops[v]) {
        case IR_CONSTANT: values[v] = ir->constants[v]; break;
        case IR_SLOT: {
            u8 *slot = arena_push(&in->memory, ir->a[v], ir->b[v] < 8 ? 8 : ir->b[v]);
            if (in->memory.used > RUN_MEMORY_MOST) fault(in, "the stack of the run passed 4 GiB", procedure);
            values[v] = (i64)(VIRTUAL_RUN + (u64)(slot - in->memory.base));
            break;
        }
        case IR_DATA: values[v] = (i64)((ir->a[v] == SECTION_RODATA ? VIRTUAL_RODATA : VIRTUAL_DATA) + ir->b[v]); break;
        case IR_PROCEDURE: values[v] = (i64)(VIRTUAL_CODE + (u64)ir->a[v] * 16); break;
        default: break;
        }
    }
    u32 block = 0;
    u32 previous = 0xFFFFFFFFu;
    bool done = false;
    while (!done && in->fault == NULL) {
        U32_Array *list = &ir->block_instructions[block];
        // The phis take their values from the edge, all at once.
        u32 first = 0;
        if (previous != 0xFFFFFFFFu) {
            U32_Array *predecessors = &ir->block_predecessors[block];
            u32 index = 0;
            while (index < predecessors->count && predecessors->items[index] != previous) index++;
            while (first < list->count && ir->ops[list->items[first]] == IR_PHI) {
                u32 phi = list->items[first];
                incoming[first] = values[ir->extra.items[ir->c[phi] + 1 + index]];
                first++;
            }
            for (u32 i = 0; i < first; i++) values[list->items[i]] = incoming[i];
        }
        u32 next = 0xFFFFFFFFu;
        for (u32 k = first; k < list->count && next == 0xFFFFFFFFu && !done && in->fault == NULL; k++) {
            u32 v = list->items[k];
            Ir_Op op = (Ir_Op)ir->ops[v];
            Ir_Type type = (Ir_Type)ir->types[v];
            u32 a = ir->a[v];
            u32 b = ir->b[v];
            i64 x = a != IR_NO_VALUE && a < ir->count ? values[a] : 0;
            i64 y = b != IR_NO_VALUE && b < ir->count ? values[b] : 0;
            bool is_signed = (ir->b2[v] & 1) != 0;
            Ir_Type operand_type = a != IR_NO_VALUE && a < ir->count ? (Ir_Type)ir->types[a] : IR_VOID;
            if (++in->steps > RUN_STEPS_MOST) fault(in, "the run passed its bound of 2^32 instructions", procedure);
            switch (op) {
            case IR_NOP: case IR_CONSTANT: case IR_SLOT: case IR_DATA: case IR_PROCEDURE: case IR_PHI: case IR_SLOT_END: break;
            case IR_PARAMETER: values[v] = a < argument_count ? run_canonical(type, arguments[a]) : 0; break;
            case IR_ADD: case IR_SUBTRACT: case IR_MULTIPLY:
                if (ir_type_is_float(operand_type)) values[v] = float_binary(op, operand_type, x, y);
                else values[v] = run_canonical(type, (i64)(op == IR_ADD ? (u64)x + (u64)y : op == IR_SUBTRACT ? (u64)x - (u64)y : (u64)x * (u64)y));
                break;
            case IR_MULTIPLY_HIGH: values[v] = (i64)int128_multiply(int128_from_u64((u64)x), int128_from_u64((u64)y)).high; break;
            case IR_DIVIDE: case IR_REMAINDER:
                if (ir_type_is_float(operand_type)) {
                    values[v] = float_binary(IR_DIVIDE, operand_type, x, y);
                } else if (y == 0) {
                    fault(in, "a division by zero", procedure);
                } else if (is_signed) {
                    if (x == (i64)((u64)1 << 63) && y == -1) fault(in, "a division of the least integer by -1", procedure);
                    else values[v] = run_canonical(type, op == IR_DIVIDE ? x / y : x % y);
                } else {
                    values[v] = run_canonical(type, (i64)(op == IR_DIVIDE ? (u64)x / (u64)y : (u64)x % (u64)y));
                }
                break;
            case IR_AND: values[v] = run_canonical(type, x & y); break;
            case IR_OR: values[v] = run_canonical(type, x | y); break;
            case IR_XOR: values[v] = run_canonical(type, x ^ y); break;
            case IR_ROTATE: {
                u32 width = ir->c[v];
                u64 mask = width == 64 ? ~(u64)0 : ((u64)1 << width) - 1;
                u64 bits = (u64)x & mask;
                u32 count = (u32)y;
                values[v] = run_canonical(type, (i64)(((bits >> count) | (bits << (width - count))) & mask));
                break;
            }
            case IR_FLOAT_MIN:
            case IR_FLOAT_MAX: {
                if (type == IR_F32) {
                    float fx = bits_f32(x);
                    float fy = bits_f32(y);
                    bool take_x = op == IR_FLOAT_MIN ? fx < fy : fx > fy;
                    values[v] = take_x ? x : y;
                } else {
                    double fx = bits_f64(x);
                    double fy = bits_f64(y);
                    bool take_x = op == IR_FLOAT_MIN ? fx < fy : fx > fy;
                    values[v] = take_x ? x : y;
                }
                break;
            }
            case IR_BYTE_SWAP: {
                u32 bytes = ir->c[v] / 8;
                u64 src = (u64)x;
                u64 out = 0;
                for (u32 bi = 0; bi < bytes; bi++) {
                    out |= ((src >> (8 * bi)) & 0xFFu) << (8 * (bytes - 1 - bi));
                }
                values[v] = run_canonical(type, (i64)out);
                break;
            }
            case IR_CTZ: {
                u32 width = ir->c[v];
                u64 mask = width == 64 ? ~(u64)0 : ((u64)1 << width) - 1;
                u64 val = (u64)x & mask;
                u32 count = 0;
                while (count < width && ((val >> count) & 1u) == 0) count++;
                values[v] = (i64)count;
                break;
            }
            case IR_CLZ: {
                u32 width = ir->c[v];
                u64 mask = width == 64 ? ~(u64)0 : ((u64)1 << width) - 1;
                u64 val = (u64)x & mask;
                u32 count = 0;
                while (count < width && ((val >> (width - 1 - count)) & 1u) == 0) count++;
                values[v] = (i64)count;
                break;
            }
            case IR_BITCAST:
                values[v] = type == IR_F32 ? (i64)(u32)x : run_canonical(type, x);
                break;
            case IR_VECTOR_MASK: {
                if (ir->b2[v] != 0) {
                    fault(in, "a vector value of the release mode in a run", procedure);
                } else {
                    u8 *src = memory_at(in, (u64)x, 16, false, procedure);
                    if (src != NULL) {
                        u64 word = 0;
                        bool bool_mode = ir->c[v] != 0;
                        for (u32 lane = 0; lane < 16; lane++) {
                            u64 bit = bool_mode ? (src[lane] != 0 ? 1u : 0u) : ((u64)(src[lane] >> 7) & 1u);
                            word |= bit << lane;
                        }
                        values[v] = (i64)word;
                    }
                }
                break;
            }
            case IR_SHIFT_LEFT:
            case IR_SHIFT_RIGHT: {
                u64 count = (u64)y;
                i64 r;
                if (count >= ir->c[v]) r = op == IR_SHIFT_RIGHT && is_signed ? (x < 0 ? -1 : 0) : 0;
                else if (op == IR_SHIFT_LEFT) r = (i64)((u64)x << count);
                else if (is_signed) r = x < 0 ? (i64)~(~(u64)x >> count) : (i64)((u64)x >> count);
                else r = (i64)((u64)x >> count);
                values[v] = run_canonical(type, r);
                break;
            }
            case IR_NEGATE:
                if (ir_type_is_float(type)) values[v] = type == IR_F32 ? (i64)((u32)x ^ 0x80000000u) : (i64)((u64)x ^ ((u64)1 << 63));
                else values[v] = run_canonical(type, (i64)(0 - (u64)x));
                break;
            case IR_NOT: values[v] = run_canonical(type, ~x); break;
            case IR_EQUAL: case IR_NOT_EQUAL: case IR_LESS: case IR_LESS_EQUAL: case IR_GREATER: case IR_GREATER_EQUAL: {
                bool r;
                if (ir_type_is_float(operand_type)) {
                    r = float_compare(op, operand_type, x, y);
                } else if (op == IR_EQUAL || op == IR_NOT_EQUAL) {
                    r = (x == y) == (op == IR_EQUAL);
                } else if (is_signed) {
                    r = op == IR_LESS ? x < y : op == IR_LESS_EQUAL ? x <= y : op == IR_GREATER ? x > y : x >= y;
                } else {
                    u64 p = (u64)x;
                    u64 q = (u64)y;
                    r = op == IR_LESS ? p < q : op == IR_LESS_EQUAL ? p <= q : op == IR_GREATER ? p > q : p >= q;
                }
                values[v] = r ? 1 : 0;
                break;
            }
            case IR_CONVERT:
                if (ir_type_is_float(type) || ir_type_is_float(operand_type)) values[v] = float_convert(type, operand_type, ir->b2[v], x);
                else values[v] = run_canonical(type, x);
                break;
            case IR_SELECT: values[v] = x != 0 ? y : values[ir->c[v]]; break;
            case IR_LOAD: {
                u64 size = type_size(type);
                u8 *at = memory_at(in, (u64)x, size, false, procedure);
                if (at != NULL) {
                    u64 raw = 0;
                    memcpy(&raw, at, size);
                    values[v] = run_canonical(type, (i64)raw);
                }
                break;
            }
            case IR_STORE: {
                u64 size = type_size((Ir_Type)ir->types[b]);
                u8 *at = memory_at(in, (u64)x, size, true, procedure);
                if (at != NULL) memcpy(at, &y, size);
                break;
            }
            case IR_COPY: {
                u8 *to = memory_at(in, (u64)x, ir->c[v], true, procedure);
                u8 *from = memory_at(in, (u64)y, ir->c[v], false, procedure);
                if (to != NULL && from != NULL) memmove(to, from, ir->c[v]);
                break;
            }
            case IR_VECTOR_LOAD: case IR_VECTOR_STORE: case IR_VECTOR_VALUE: case IR_VECTOR_EXTRACT: case IR_VECTOR_INSERT:
            case IR_VECTOR_BROADCAST: case IR_VECTOR_PAIR:
                // The release mode makes them; a run runs the IR of the debug mode.
                fault(in, "a vector value of the release mode in a run", procedure);
                break;
            case IR_VECTOR: {
                // The lanes one by one, as the scalar operations of the IR give them.
                Vector_Op operation = (Vector_Op)ir->b2[v];
                bool shift = operation == VECTOR_SHIFT_LEFT || operation == VECTOR_SHIFT_RIGHT;
                u8 *to = memory_at(in, (u64)x, 16, true, procedure);
                u8 *left = memory_at(in, (u64)y, 16, false, procedure);
                u8 *right = shift ? left : memory_at(in, (u64)values[ir->c[v]], 16, false, procedure);
                u64 shift_count = shift ? (u64)values[ir->c[v]] : 0;
                if (to != NULL && left != NULL && right != NULL) {
                    u64 size = type_size(type);
                    u64 bits = size * 8;
                    u8 lanes[16];
                    for (u64 at = 0; at + size <= 16; at += size) {
                        u64 p = 0;
                        u64 q = 0;
                        memcpy(&p, left + at, size);
                        if (!shift) memcpy(&q, right + at, size);
                        u64 r = 0;
                        if (ir_type_is_float(type)) {
                            static const Ir_Op float_ops[] = {IR_ADD, IR_SUBTRACT, IR_MULTIPLY, IR_DIVIDE};
                            r = (u64)float_binary(float_ops[operation], type, (i64)p, (i64)q);
                        } else {
                            switch (operation) {
                            case VECTOR_ADD: r = p + q; break;
                            case VECTOR_SUBTRACT: r = p - q; break;
                            case VECTOR_MULTIPLY: r = p * q; break;
                            case VECTOR_AND: r = p & q; break;
                            case VECTOR_OR: r = p | q; break;
                            case VECTOR_XOR: r = p ^ q; break;
                            case VECTOR_AND_NOT: r = p & ~q; break;
                            case VECTOR_EQUAL: r = p == q ? 1u : 0u; break;
                            case VECTOR_SHIFT_LEFT: r = shift_count >= bits ? 0 : (p << shift_count); break;
                            case VECTOR_SHIFT_RIGHT:
                                if (type == IR_S16 || type == IR_S32) {
                                    i64 sp = type == IR_S16 ? (i64)(i16)p : (i64)(i32)p;
                                    r = (u64)(sp >> (shift_count >= bits ? bits - 1 : shift_count));
                                } else {
                                    r = shift_count >= bits ? 0 : (p >> shift_count);
                                }
                                break;
                            default: break;
                            }
                        }
                        memcpy(lanes + at, &r, size);
                    }
                    memcpy(to, lanes, 16);
                }
                break;
            }
            case IR_ZERO: {
                u8 *to = memory_at(in, (u64)x, ir->c[v], true, procedure);
                if (to != NULL) memset(to, 0, ir->c[v]);
                break;
            }
            case IR_BOUNDS:
                if ((u64)x >= (u64)y && ir->c[v] != IR_NO_VALUE && in->program->bounds_failed_procedure != NO_PROCEDURE) {
                    // bounds_failed with the index, the limit, the kind and the place; its
                    // handler may fault first, and the first fault stays.
                    u32 meta = ir->c[v];
                    u64 file_ptr = VIRTUAL_RODATA + ir->extra.items[meta + 1];
                    u64 file_len = ir->extra.items[meta + 2];
                    u32 line = ir->extra.items[meta + 3];
                    u32 column = ir->extra.items[meta + 4];
                    u64 proc_ptr = VIRTUAL_RODATA + ir->extra.items[meta + 5];
                    u64 proc_len = ir->extra.items[meta + 6];
                    u8 *place = arena_push(&in->heap, 40, 8);
                    memcpy(place + 0, &file_ptr, 8);
                    memcpy(place + 8, &file_len, 8);
                    memcpy(place + 16, &line, 4);
                    memcpy(place + 20, &column, 4);
                    memcpy(place + 24, &proc_ptr, 8);
                    memcpy(place + 32, &proc_len, 8);
                    u64 place_addr = VIRTUAL_HEAP + (u64)(place - in->heap.base);
                    i64 passed[4] = {x, y, ir->b2[v] & 1, (i64)place_addr};
                    i64 returned[4] = {0, 0, 0, 0};
                    call(in, in->program->bounds_failed_procedure, passed, 4, returned, procedure);
                }
                if ((u64)x >= (u64)y) fault(in, "an index out of its bounds", procedure);
                break;
            case IR_CALL:
            case IR_CALL_INDIRECT: {
                i64 passed[262];
                u32 count = call_arguments(ir, values, v, passed);
                u32 target = a;
                if (op == IR_CALL_INDIRECT) {
                    u64 address = (u64)x;
                    target = address >= VIRTUAL_CODE && (address - VIRTUAL_CODE) % 16 == 0 ? (u32)((address - VIRTUAL_CODE) / 16) : 0xFFFFFFFFu;
                }
                i64 returned[4] = {0, 0, 0, 0};
                call(in, target, passed, count, returned, procedure);
                values[v] = run_canonical(type, returned[0]);
                more[(u64)v * 3] = returned[1];
                more[(u64)v * 3 + 1] = returned[2];
                more[(u64)v * 3 + 2] = returned[3];
                break;
            }
            case IR_RESULT: values[v] = run_canonical(type, b >= 1 && b <= 3 ? more[(u64)a * 3 + b - 1] : 0); break;
            case IR_JUMP: next = a; break;
            case IR_BRANCH: next = x != 0 ? b : ir->c[v]; break;
            case IR_RETURN: {
                u32 returned = ir->c[v];
                for (u32 i = 0; i < ir->extra.items[returned] && i < 4; i++) results[i] = values[ir->extra.items[returned + 1 + i]];
                done = true;
                break;
            }
            case IR_TRAP: fault(in, "a trap: an assert, a panic or an unreachable", procedure); break;
            case IR_CONTEXT: values[v] = (i64)in->context; break;
            case IR_ATOMIC: {
                // One thread: an atomic is its plain operation.
                u32 kind = ir->b2[v] & 15;
                u64 size = type_size(type);
                u8 *at = memory_at(in, (u64)x, size, true, procedure);
                if (at != NULL) {
                    u64 raw = 0;
                    memcpy(&raw, at, size);
                    i64 old = run_canonical(type, (i64)raw);
                    i64 next = y;
                    switch (kind) {
                    case ATOMIC_ADD: next = (i64)((u64)old + (u64)y); break;
                    case ATOMIC_SUBTRACT: next = (i64)((u64)old - (u64)y); break;
                    case ATOMIC_AND: next = old & y; break;
                    case ATOMIC_OR: next = old | y; break;
                    case ATOMIC_XOR: next = old ^ y; break;
                    case ATOMIC_NAND: next = ~(old & y); break;
                    case ATOMIC_CAS: next = old == y ? values[ir->c[v]] : old; break;
                    default: break;
                    }
                    if (kind == ATOMIC_CAS) more[(u64)v * 3] = old == y ? 1 : 0;
                    memcpy(at, &next, size);
                    values[v] = old;
                }
                break;
            }
            case IR_FENCE: break;
            case IR_PAUSE: break;
            case IR_SQRT: values[v] = float_sqrt(type, x); break;
            case IR_MOVE: {
                u64 count = (u64)values[ir->c[v]];
                if (count != 0) {
                    u8 *to = memory_at(in, (u64)x, count, true, procedure);
                    u8 *from = memory_at(in, (u64)y, count, false, procedure);
                    if (to != NULL && from != NULL) memmove(to, from, count);
                }
                break;
            }
            case IR_FILL: {
                u64 count = (u64)y;
                u8 *to = count != 0 ? memory_at(in, (u64)x, count, true, procedure) : NULL;
                if (to != NULL) memset(to, 0, count);
                break;
            }
            case IR_CYCLES: fault(in, "read_cycle_counter at compile time: the output must not depend on the time", procedure); break;
            case IR_CPUID: fault(in, "x86_cpuid at compile time: the output must not depend on the host", procedure); break;
            case IR_XGETBV: fault(in, "x86_xgetbv at compile time: the output must not depend on the host", procedure); break;
            case IR_RDRAND: case IR_RDSEED: fault(in, "x86_rdrand and x86_rdseed at compile time: the output must not depend on the host", procedure); break;
            case IR_X86: x86_run(in, ir, v, values, more, procedure); break;
            case IR_BREAKPOINT: fault(in, "a debug trap", procedure); break;
            case IR_SYSCALL: fault(in, "a system call at compile time requires --impure", procedure); break;
            case IR_HOST: {
                i64 passed[8] = {0, 0, 0, 0, 0, 0, 0, 0};
                u32 list = ir->c[v];
                for (u32 i = 0; i < ir->extra.items[list] && i < 8; i++) passed[i] = values[ir->extra.items[list + 1 + i]];
                values[v] = host_call(in, (Builtin)a, passed, procedure);
                break;
            }
            case IR_SET_CONTEXT: in->context = (u64)x; break;
            }
        }
        if (!done && next == 0xFFFFFFFFu && in->fault == NULL) fault(in, "a block with no end", procedure);
        previous = block;
        block = next;
    }
    scratch_end(scratch);
    if (!keep) temp_end(frame);
}

static bool type_holds_pointers(Types *types, u32 type) {
    bool result = false;
    switch ((Type_Kind)types->kinds[type]) {
    case KIND_STRUCT:
        for (u32 i = 0; i < types->field_counts[type] && !result; i++) result = type_holds_pointers(types, types->field_types[types->field_firsts[type] + i]);
        break;
    case KIND_ARRAY: result = type_holds_pointers(types, types->elements[type]); break;
    case KIND_INTEGER: case KIND_FLOAT: case KIND_BOOLEAN: case KIND_ENUM: case KIND_BIT_SET: break;
    default: result = true; break;
    }
    return result;
}

static Interpreter *interpreter_of(Checker *c) {
    if (c->interpreter == NULL) {
        Interpreter *in = ARENA_PUSH_ARRAY(c->arena, Interpreter, 1);
        in->checker = c;
        in->program = c->program;
        if (!arena_create(&in->arena, (u64)1 << 36) || !arena_create(&in->memory, RUN_MEMORY_MOST + ((u64)1 << 20)) || !arena_create(&in->data, VIRTUAL_SECTION_SIZE) ||
            !arena_create(&in->heap, VIRTUAL_SECTION_SIZE)) {
            fault_stop(__FILE__, __LINE__, "the system refused to reserve the memory of the interpreter");
        }
        in->irs = ARENA_PUSH_ARRAY(&in->arena, Ir *, c->program->procedure_capacity);
        c->interpreter = in;
    }
    return c->interpreter;
}

void interpreter_destroy(Checker *c) {
    Interpreter *in = c->interpreter;
    if (in != NULL) {
        arena_destroy(&in->arena);
        arena_destroy(&in->memory);
        arena_destroy(&in->data);
        arena_destroy(&in->heap);
        for (u32 i = 0; i < in->workspace_count; i++) {
            workspace_release_program(&in->workspaces[i]);
            arena_destroy(&in->workspaces[i].arena);
        }
    }
}

static u64 jit_page_up(u64 value) {
    u64 result = (value + 4095) & ~(u64)4095;
    return result;
}

static i64 native_host_trampoline(void *raw_interpreter, u32 builtin, const i64 *arguments, u32 procedure) {
    Interpreter *in = (Interpreter *)raw_interpreter;
    i64 result = 0;
    if (in->fault == NULL) {
        result = host_call(in, (Builtin)builtin, arguments, procedure);
    }
    return result;
}

static void jit_enqueue_procedure(Arena *arena, U32_Array *queue, u8 *queued, u32 procedure, u32 limit) {
    if (procedure < limit && !queued[procedure]) {
        queued[procedure] = 1;
        u32_array_push(arena, queue, procedure);
    }
}

static void jit_scan_ir_procedures(Arena *arena, Program *program, const Ir *ir, U32_Array *queue, u8 *queued) {
    for (u32 v = 0; v < ir->count; v++) {
        Ir_Op op = (Ir_Op)ir->ops[v];
        if (op == IR_CALL || op == IR_PROCEDURE) {
            jit_enqueue_procedure(arena, queue, queued, ir->a[v], program->procedure_count);
        } else if (op == IR_BOUNDS && program->bounds_failed_procedure < program->procedure_count) {
            jit_enqueue_procedure(arena, queue, queued, program->bounds_failed_procedure, program->procedure_count);
        }
    }
}

static Operand run_expression_native(Checker *c, u32 node, u32 expression, u32 type) {
    Interpreter *in = interpreter_of(c);
    Program *program = c->program;
    Types *types = c->types;
    Operand result = {MODE_INVALID, TYPE_INVALID, 0};

    Arena jit_arena;
    Arena jit_code;
    if (!arena_create(&jit_arena, (u64)1 << 32) || !arena_create(&jit_code, (u64)1 << 30)) {
        fault_stop(__FILE__, __LINE__, "the system refused to reserve memory for --impure #run");
    }

    Ir run_ir;
    u32 errors = program->source.error_count;
    lower_run(&jit_arena, program, expression, &run_ir);
    bool ok = program->source.error_count == errors;

    // Place all typed globals and in-memory constants before collecting data_pointers.
    if (ok) {
        Entities *e = &program->entities;
        Source *s = &program->source;
        for (u32 entity = 0; entity < e->count; entity++) {
            u32 entity_type = e->types[entity];
            bool typed = entity_type != TYPE_INVALID && e->nodes[entity] != 0 && s->node_kinds[e->nodes[entity]] == NODE_DECLARATION;
            bool variable = e->kinds[entity] == ENTITY_VARIABLE && (e->flags[entity] & ENTITY_GLOBAL) && !(e->flags[entity] & ENTITY_ALIAS);
            bool constant = e->kinds[entity] == ENTITY_CONSTANT && type_in_memory(types, entity_type);
            if (typed && (variable || constant)) data_global(program, entity);
        }
        data_emit_compiler_rtti(program);
    }

    // Discover and lower the transitive call/reference graph for this #run.
    u32 capacity = program->procedure_capacity;
    u8 *queued = ARENA_PUSH_ARRAY(&jit_arena, u8, capacity);
    Ir **proc_irs = ARENA_PUSH_ARRAY(&jit_arena, Ir *, capacity);
    u32 *proc_starts = ARENA_PUSH_ARRAY(&jit_arena, u32, capacity);
    U32_Array queue = {0};

    if (ok) {
        jit_scan_ir_procedures(&jit_arena, program, &run_ir, &queue, queued);
        u32 data_pointer_cursor = 0;
        u32 cursor = 0;
        while (ok && (cursor < queue.count || data_pointer_cursor + 3 < program->data_pointers.count)) {
            while (data_pointer_cursor + 3 < program->data_pointers.count) {
                u32 target_section = program->data_pointers.items[data_pointer_cursor + 2];
                u32 target_offset = program->data_pointers.items[data_pointer_cursor + 3];
                if (target_section == SECTION_PROCEDURE) {
                    jit_enqueue_procedure(&jit_arena, &queue, queued, target_offset, program->procedure_count);
                }
                data_pointer_cursor += 4;
            }
            if (cursor < queue.count) {
                u32 p = queue.items[cursor++];
                if (program->procedure_imports[p]) continue;
                u32 before_errors = program->source.error_count;
                if (!c->procedure_done[p]) check_body_unit(c, p);
                if (c->procedure_waiting[p]) {
                    unit_wait(c, WAIT_BODY, p, (Text){NULL, 0}, 0);
                    ok = false;
                } else if (!c->procedure_complete[p] || program->source.error_count != before_errors) {
                    ok = false;
                } else {
                    Ir *ir = ARENA_PUSH_ARRAY(&jit_arena, Ir, 1);
                    lower(&jit_arena, program, p, ir, NULL);
                    if (program->source.error_count != before_errors) {
                        ok = false;
                    } else {
                        proc_irs[p] = ir;
                        jit_scan_ir_procedures(&jit_arena, program, ir, &queue, queued);
                    }
                }
            }
        }
    }

    // Emit native x86-64 code for every reachable procedure and the entry thunk.
    Emitter emitter = {&jit_code, &jit_arena, {0}, {0}, program->source.options != NULL && program->source.options->no_simd};
    u32 entry_offset = 0;
    if (ok) {
        for (u32 i = 0; i < queue.count && ok; i++) {
            u32 p = queue.items[i];
            proc_starts[p] = x64_code_offset(&emitter);
            if (program->procedure_imports[p]) {
                Text sym_name = procedure_name(program, p);
                void *address = system_foreign_symbol(sym_name);
                if (address == NULL) {
                    Output *out = program->source.diagnostics;
                    error_at(c, node, "cannot resolve foreign procedure for --impure #run");
                    output_c(out, "    unresolved symbol: ");
                    output_text(out, sym_name);
                    output_c(out, "\n");
                    ok = false;
                } else {
                    // 16-byte register-clean indirect jump: jmp qword ptr [rip+0]; <u64 address>; int3; int3
                    u8 stub[16] = {0xFF, 0x25, 0x00, 0x00, 0x00, 0x00, 0, 0, 0, 0, 0, 0, 0, 0, 0xCC, 0xCC};
                    u64 target_address = (u64)address;
                    memcpy(stub + 6, &target_address, 8);
                    u8 *to = arena_push_uninitialized(emitter.code, 16, 1);
                    memcpy(to, stub, 16);
                }
            } else {
                x64_generate_jit_ir(&jit_arena, program, proc_irs[p], p, &emitter, (void *)native_host_trampoline, in);
            }
        }
        if (ok) {
            entry_offset = x64_code_offset(&emitter);
            x64_generate_jit_ir(&jit_arena, program, &run_ir, NO_PROCEDURE, &emitter, (void *)native_host_trampoline, in);
        }
    }

    // Build flat W^X host image (RX code, R rodata, RW data), bind linux_slots, execute, and unmap.
    if (ok) {
        u64 code_size = jit_code.used;
        u64 rodata_size = program->rodata.used;
        u64 data_size = program->data.used;
        u64 rodata_start = jit_page_up(code_size);
        if (rodata_start == 0) rodata_start = 4096;
        u64 data_start = rodata_start + jit_page_up(rodata_size);
        u64 image_size = data_start + jit_page_up(data_size);
        if (image_size == 0) image_size = 4096;

        u8 *memory = (u8 *)system_code_memory(image_size);
        if (memory == NULL) {
            error_at(c, node, "the system refused executable memory for --impure #run");
        } else {
            memcpy(memory, jit_code.base, code_size);
            if (rodata_size > 0) memcpy(memory + rodata_start, program->rodata.base, rodata_size);
            if (data_size > 0) memcpy(memory + data_start, program->data.base, data_size);

            // Patch internal calls and IR_PROCEDURE rip-relative references.
            for (u32 i = 0; i + 1 < emitter.call_offsets.count; i += 2) {
                u32 at = emitter.call_offsets.items[i];
                u32 target = emitter.call_offsets.items[i + 1];
                u32 relative = (u32)(i32)(proc_starts[target] - (at + 4));
                memcpy(memory + at, &relative, 4);
            }
            // Patch code-to-rodata/data rip-relative references.
            u64 starts[3] = {0, rodata_start, data_start};
            for (u32 i = 0; i + 2 < emitter.references.count; i += 3) {
                u64 place = emitter.references.items[i];
                u64 target = starts[emitter.references.items[i + 1]] + emitter.references.items[i + 2];
                i32 relative = (i32)(target - (place + 4));
                memcpy(memory + place, &relative, 4);
            }
            // Patch data/rodata pointers to absolute host addresses inside `memory`.
            for (u32 i = 0; i + 3 < program->data_pointers.count; i += 4) {
                u32 section = program->data_pointers.items[i];
                u64 place = starts[section] + program->data_pointers.items[i + 1];
                u32 target_section = program->data_pointers.items[i + 2];
                u32 target_offset = program->data_pointers.items[i + 3];
                u64 target = target_section == SECTION_PROCEDURE
                                 ? (u64)memory + proc_starts[target_offset]
                                 : (u64)memory + starts[target_section] + target_offset;
                memcpy(memory + place, &target, 8);
            }
            // Bind std:sys/linux `linux_slots` on Linux if referenced by this #run.
            for (u32 entity = 1; entity < program->entities.count; entity++) {
                if (program->entities.kinds[entity] == ENTITY_VARIABLE &&
                    (program->entities.flags[entity] & ENTITY_GLOBAL) &&
                    program->global_offsets[entity] != 0 &&
                    text_equal(program->entities.names[entity], TEXT("linux_slots"))) {
                    u32 entity_type = program->entities.types[entity];
                    if (entity_type != TYPE_INVALID && types->sizes[entity_type] == 24 * 8) {
                        u64 offset = program->global_offsets[entity] - 1;
                        system_linux_slots_bind(memory + data_start + offset);
                    }
                }
            }

            // Strict W^X: RX for code, R for rodata, RW for data.
            bool protected_ok = system_memory_protect(memory, rodata_start, true, false) &&
                                system_memory_protect(memory + rodata_start, data_start - rodata_start, false, false);
            if (!protected_ok) {
                error_at(c, node, "the system refused W^X memory protection for --impure #run");
            } else {
                u64 context_words[512];
                u64 context_size = types->sizes[program->context_type];
                if (context_size > sizeof(context_words)) fault_stop(__FILE__, __LINE__, "the context of the #run passed its bound");
                memcpy(context_words, memory + rodata_start + program->context_default_offset, context_size);
                i64 zero_args[6] = {0, 0, 0, 0, 0, 0};

                in->fault = NULL;
                in->memory.used = 0;
                in->native = true;
                u64 raw = runner_call_raw(memory + entry_offset, zero_args, context_words);
                in->native = false;

                if (in->fault != NULL) {
                    Output *out = program->source.diagnostics;
                    error_at(c, node, "the #run stopped");
                    output_c(out, "    ");
                    output_c(out, in->fault);
                    if (in->fault_procedure != NO_PROCEDURE) {
                        output_c(out, ", in ");
                        output_text(out, procedure_name(program, in->fault_procedure));
                    }
                    output_c(out, "\n");
                } else if (type == TYPE_VOID) {
                    result.mode = MODE_NO_VALUE;
                    result.type = TYPE_VOID;
                } else {
                    Type_Kind kind = (Type_Kind)types->kinds[type];
                    result.type = type;
                    result.mode = MODE_CONSTANT;
                    if (kind == KIND_BOOLEAN) {
                        result.constant = constant_boolean(c, (raw & 1) != 0);
                    } else if ((kind == KIND_INTEGER || kind == KIND_ENUM) && types->sizes[type] == 16) {
                        Int128 wide = int128_from_u64(0);
                        if (raw >= 4096) {
                            memcpy(&wide.low, (const void *)raw, 8);
                            memcpy(&wide.high, (const void *)(raw + 8), 8);
                        }
                        result.constant = constant_integer(c, wide);
                    } else if (kind == KIND_INTEGER || kind == KIND_ENUM) {
                        u32 bits = (u32)types->sizes[type] * 8;
                        u64 value = raw;
                        if (bits > 0 && bits < 64) {
                            u64 mask = ((u64)1 << bits) - 1;
                            value &= mask;
                            if ((types->flags[type] & TYPE_FLAG_SIGNED) && ((value >> (bits - 1)) & 1)) value |= ~mask;
                        }
                        bool negative = (types->flags[type] & TYPE_FLAG_SIGNED) && (i64)value < 0;
                        Int128 wide = int128_from_u64(value);
                        if (negative) wide.high = ~(u64)0;
                        result.constant = constant_integer(c, wide);
                    } else if (kind == KIND_STRING) {
                        if (raw < 4096) {
                            error_at(c, node, "the string of the #run is nil");
                            result.mode = MODE_INVALID;
                        } else {
                            u64 data = 0;
                            u64 count = 0;
                            memcpy(&data, (const void *)raw, 8);
                            memcpy(&count, (const void *)(raw + 8), 8);
                            u8 *copy = arena_push(c->arena, count + 1, 1);
                            if (count > 0 && data >= 4096) memcpy(copy, (const void *)data, count);
                            result.constant = constant_string(c, (Text){copy, count});
                        }
                    } else if ((kind == KIND_STRUCT || kind == KIND_ARRAY) && !type_holds_pointers(types, type)) {
                        u64 size = types->sizes[type];
                        if (raw < 4096) {
                            error_at(c, node, "the value of the #run is nil");
                            result.mode = MODE_INVALID;
                        } else {
                            u8 *copy = arena_push(c->arena, size, 16);
                            memcpy(copy, (const void *)raw, size);
                            result.constant = constant_bytes(c, (Text){copy, size});
                        }
                    } else {
                        error_at(c, node, "this type cannot leave an --impure #run yet");
                        result.mode = MODE_INVALID;
                    }
                }
            }
            system_release(memory, image_size);
        }
    }

    arena_destroy(&jit_code);
    arena_destroy(&jit_arena);
    return result;
}

Operand run_expression(Checker *c, u32 node, u32 expression, u32 type) {
    if (c->speculative || c->unit_waits) {
        // A run waits for the check on one thread; in a unit that waits, for
        // the check of the unit again.
        if (c->speculative) speculation_fail();
        Operand none = {0};
        return none;
    }
    if (c->program->source.options != NULL && c->program->source.options->impure) {
        Operand native_result = run_expression_native(c, node, expression, type);
        return native_result;
    }
    Interpreter *in = interpreter_of(c);
    Program *program = c->program;
    Types *types = c->types;
    Operand result = {MODE_INVALID, TYPE_INVALID, 0};
    Ir ir;
    u32 errors = program->source.error_count;
    lower_run(&in->arena, program, expression, &ir);
    if (program->source.error_count == errors) {
        in->fault = NULL;
        in->steps = 0;
        in->depth = 0;
        in->memory.used = 0;
        // The default context, in the memory of the run.
        u64 context_size = types->sizes[program->context_type];
        u8 *context = arena_push(&in->memory, context_size, 16);
        memcpy(context, program->rodata.base + program->context_default_offset, context_size);
        in->context = VIRTUAL_RUN + (u64)(context - in->memory.base);
        i64 results[4] = {0, 0, 0, 0};
        execute(in, &ir, NO_PROCEDURE, NULL, 0, results, true);
        if (in->fault != NULL && c->unit_waits) {
            // It called a procedure that waits: the unit checks again later.
        } else if (in->fault != NULL) {
            Output *out = program->source.diagnostics;
            error_at(c, node, "the #run stopped");
            output_c(out, "    ");
            output_c(out, in->fault);
            if (in->fault_procedure != NO_PROCEDURE) {
                output_c(out, ", in ");
                output_text(out, procedure_name(program, in->fault_procedure));
            }
            output_c(out, "\n");
        } else if (type == TYPE_VOID) {
            result.mode = MODE_NO_VALUE;
            result.type = TYPE_VOID;
        } else {
            Type_Kind kind = (Type_Kind)types->kinds[type];
            u64 value = (u64)results[0];
            result.type = type;
            result.mode = MODE_CONSTANT;
            if (kind == KIND_FLOAT) {
                result.constant = constant_float(c, types->sizes[type] == 4 ? (double)bits_f32((i64)value) : bits_f64((i64)value));
            } else if (kind == KIND_BOOLEAN) {
                result.constant = constant_boolean(c, value != 0);
            } else if ((kind == KIND_INTEGER || kind == KIND_ENUM) && types->sizes[type] == 16) {
                u8 *at = memory_at(in, value, 16, false, NO_PROCEDURE);
                Int128 wide = int128_from_u64(0);
                if (at != NULL) {
                    memcpy(&wide.low, at, 8);
                    memcpy(&wide.high, at + 8, 8);
                }
                result.constant = constant_integer(c, wide);
            } else if (kind == KIND_INTEGER || kind == KIND_ENUM) {
                bool negative = (types->flags[type] & TYPE_FLAG_SIGNED) && (i64)value < 0;
                Int128 wide = int128_from_u64(value);
                if (negative) wide.high = ~(u64)0;
                result.constant = constant_integer(c, wide);
            } else if (kind == KIND_STRING) {
                u8 *at = memory_at(in, value, 16, false, NO_PROCEDURE);
                u64 data = 0;
                u64 count = 0;
                if (at != NULL) {
                    memcpy(&data, at, 8);
                    memcpy(&count, at + 8, 8);
                }
                u8 *bytes = count > 0 ? memory_at(in, data, count, false, NO_PROCEDURE) : NULL;
                if (at == NULL || (count > 0 && bytes == NULL)) {
                    error_at(c, node, "the string of the #run is outside the memory of the run");
                    result.mode = MODE_INVALID;
                } else {
                    u8 *copy = arena_push(c->arena, count + 1, 1);
                    if (count > 0) memcpy(copy, bytes, count);
                    result.constant = constant_string(c, (Text){copy, count});
                }
            } else if ((kind == KIND_STRUCT || kind == KIND_ARRAY) && !type_holds_pointers(types, type)) {
                u64 size = types->sizes[type];
                u8 *at = memory_at(in, value, size, false, NO_PROCEDURE);
                if (at == NULL) {
                    error_at(c, node, "the value of the #run is outside the memory of the run");
                    result.mode = MODE_INVALID;
                } else {
                    u8 *copy = arena_push(c->arena, size, 16);
                    memcpy(copy, at, size);
                    result.constant = constant_bytes(c, (Text){copy, size});
                }
            } else {
                error_with_type(c, node, "a #run gives a value with no pointer, or a string, and this value has the type", type);
                result.mode = MODE_INVALID;
            }
        }
    }
    return result;
}
