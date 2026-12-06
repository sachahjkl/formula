// The scopes, the entities, the declarations at the level of the file and
// their resolution on demand, the types that type expressions name, and the
// driver of the typecheck.
#include "checker.h"
#include "jobs.h"
#include "data.h"

#define LOCAL_CAPACITY ((u32)1 << 16)

static bool names_global_variable(Checker *c, u32 node);

// The end of the text of a node: the end of its last token. diagnostic_end
// keeps the line of the first token only.
u32 error_node_end(Source *s, u32 node) {
    u32 last = s->node_ends[node];
    u32 result = token_end(s, s->node_tokens[node]);
    if (last > s->node_tokens[node] && last < s->token_count) {
        u32 last_end = token_end(s, last);
        if (last_end > result) result = last_end;
    }
    return result;
}

// The first token of the text of a node: an operator or a postfix form
// starts at its left operand. A selector keeps its name: its errors are
// about the field.
u32 error_node_start(Source *s, u32 node) {
    u32 result = s->node_tokens[node];
    u32 at = node;
    bool left = true;
    while (left && at != 0) {
        Node_Kind kind = (Node_Kind)s->node_kinds[at];
        left = kind == NODE_BINARY || kind == NODE_CALL || kind == NODE_INDEX || kind == NODE_DEREFERENCE ||
               kind == NODE_TYPE_ASSERTION || kind == NODE_OR_ELSE || kind == NODE_OR_RETURN;
        if (left) {
            at = s->node_a[at];
            if (at != 0 && s->node_tokens[at] < result) result = s->node_tokens[at];
        }
    }
    return result;
}

void error_at(Checker *c, u32 node, const char *message) {
    Source *s = c->source;
    if (c->speculative) {
        // A diagnostic is written in the order of the procedures: on one thread.
        speculation_fail();
    } else if (!c->unit_waits) {
        // A unit that waits checks again later: what it says now may come from its wait.
        u32 token = error_node_start(s, node);
        diagnostic_begin(s, s->token_starts[token], message);
        diagnostic_end(s, s->token_starts[token], error_node_end(s, node));
        s->error_count++;
    }
}

void error_with_type(Checker *c, u32 node, const char *message, u32 type) {
    Source *s = c->source;
    if (c->speculative) {
        speculation_fail();
    } else if (!c->unit_waits) {
        u32 token = error_node_start(s, node);
        u32 offset = s->token_starts[token];
        // The message, then the type: "message: ^i32".
        diagnostic_begin(s, offset, message);
        output_c(s->diagnostics, ": ");
        type_print(c->types, type, s->diagnostics);
        diagnostic_end(s, offset, error_node_end(s, node));
        s->error_count++;
    }
}

#define NAME_DISTANCE_LONGEST 64

static u8 lower_case(u8 c) {
    return c >= 'A' && c <= 'Z' ? (u8)(c + 32) : c;
}

// The edit distance of two names (Damerau, the optimal alignment form): an
// insertion, a deletion, a change of a byte other than its case, or a swap
// of two neighbours is one edit. Long names are not compared.
static u32 name_distance(Text a, Text b) {
    u32 result = NAME_DISTANCE_LONGEST;
    if (a.count < NAME_DISTANCE_LONGEST && b.count < NAME_DISTANCE_LONGEST) {
        u32 rows[3][NAME_DISTANCE_LONGEST + 1];
        u32 *two_back = rows[0];
        u32 *back = rows[1];
        u32 *current = rows[2];
        for (u32 j = 0; j <= b.count; j++) back[j] = j;
        for (u32 i = 1; i <= a.count; i++) {
            current[0] = i;
            for (u32 j = 1; j <= b.count; j++) {
                u32 change = lower_case(a.bytes[i - 1]) == lower_case(b.bytes[j - 1]) ? 0 : 1;
                u32 best = back[j - 1] + change;
                if (back[j] + 1 < best) best = back[j] + 1;
                if (current[j - 1] + 1 < best) best = current[j - 1] + 1;
                bool swap = i > 1 && j > 1 && a.bytes[i - 1] == b.bytes[j - 2] && a.bytes[i - 2] == b.bytes[j - 1];
                if (swap && two_back[j - 2] + 1 < best) best = two_back[j - 2] + 1;
                current[j] = best;
            }
            u32 *free_row = two_back;
            two_back = back;
            back = current;
            current = free_row;
        }
        result = back[b.count];
    }
    return result;
}

// The most edits that a suggestion may take: none but the case for a name
// of one byte, else about one edit for three bytes.
static u32 name_distance_most(Text name) {
    return name.count <= 1 ? 0 : name.count <= 3 ? 1 : name.count <= 7 ? 2 : 3;
}

typedef struct Suggestion {
    Text name;
    Text best;
    u32 distance;
} Suggestion;

static void suggestion_consider(Suggestion *s, Text candidate) {
    if (candidate.count > 0 && !text_equal(candidate, s->name) && !text_equal(candidate, TEXT("_"))) {
        u32 distance = name_distance(s->name, candidate);
        if (distance < s->distance) {
            s->distance = distance;
            s->best = candidate;
        }
    }
}

static void suggestion_table(Suggestion *s, Checker *c, u32 *slots, u32 capacity) {
    for (u32 i = 0; i < capacity; i++) {
        if (slots[i] != 0) suggestion_consider(s, c->program->entities.names[slots[i] - 1]);
    }
}

static void suggestion_output(Output *out, Suggestion *s) {
    if (s->best.count > 0) {
        output_c(out, "    help: did you mean \x60");
        output_text(out, s->best);
        output_c(out, "\x60?\n");
    }
}

void suggest_name(Checker *c, Text name) {
    Suggestion s = {name, {NULL, 0}, name_distance_most(name) + 1};
    // The order of the scopes is the order of the lookup, so a local wins a tie.
    for (u32 i = c->local_count; i > 0; i--) {
        if (c->locals[i - 1] != 0) suggestion_consider(&s, c->program->entities.names[c->locals[i - 1]]);
    }
    u32 file = c->current_file;
    for (u32 i = 0; i < c->file_import_counts[file]; i++) suggestion_consider(&s, c->program->entities.names[c->imports.items[c->file_import_firsts[file] + i]]);
    u32 module = c->source->file_modules[file];
    suggestion_table(&s, c, c->module_slots[module], c->module_capacities[module]);
    suggestion_table(&s, c, c->universe_slots, c->universe_capacity);
    u32 prelude = c->source->prelude_module;
    if (prelude != 0) suggestion_table(&s, c, c->module_slots[prelude], c->module_capacities[prelude]);
    suggestion_output(c->diagnostics, &s);
}

void suggest_field(Checker *c, u32 type, Text name) {
    Types *types = c->types;
    Suggestion s = {name, {NULL, 0}, name_distance_most(name) + 1};
    u32 first = types->field_firsts[type];
    u32 count = types->field_counts[type];
    for (u32 i = 0; i < count; i++) suggestion_consider(&s, types->field_names[first + i]);
    Output *out = c->diagnostics;
    if (s.best.count > 0) {
        suggestion_output(out, &s);
    } else if (count > 0 && count <= 8) {
        output_c(out, "    note: the fields are ");
        for (u32 i = 0; i < count; i++) {
            if (i > 0) output_c(out, i + 1 == count ? " and " : ", ");
            output_text(out, types->field_names[first + i]);
        }
        output_c(out, "\n");
    }
}

// An entity of the range of the body that the speculative check checks.
bool entity_owned(Checker *c, u32 entity) {
    return entity >= c->entity_first && entity < c->entity_next;
}

// The last entity, constant and procedure take the writes of a speculation
// that failed; nothing reads them.
u32 entity_add(Checker *c, Entity_Kind kind, Text name, u32 node) {
    Entities *e = &c->program->entities;
    u32 result;
    if (c->speculative && c->entity_next == c->entity_limit) {
        speculation_fail();
        result = e->capacity - 1;
    } else if (c->speculative) {
        result = c->entity_next++;
    } else {
        if (e->count == e->capacity - 1) fault_stop(__FILE__, __LINE__, "the entities passed their bound");
        result = e->count++;
    }
    e->kinds[result] = (u8)kind;
    e->names[result] = name;
    e->nodes[result] = node;
    e->procedures[result] = NO_PROCEDURE;
    // Fresh arena pages are already zeroed (ENTITY_UNRESOLVED == 0, TYPE_INVALID == 0);
    // only reset the shared trash slot when speculation overflows.
    if (result == e->capacity - 1) {
        e->states[result] = ENTITY_UNRESOLVED;
        e->value_indexes[result] = 0;
        e->types[result] = TYPE_INVALID;
        e->constants[result] = 0;
        e->flags[result] = 0;
    }
    return result;
}

static u32 constant_add(Checker *c, Constant_Kind kind) {
    Constants *k = &c->program->constants;
    u32 result;
    if (c->speculative && c->constant_next == c->constant_limit) {
        speculation_fail();
        result = k->capacity - 1;
    } else if (c->speculative) {
        result = c->constant_next++;
    } else {
        if (k->count == k->capacity - 1) fault_stop(__FILE__, __LINE__, "the constants passed their bound");
        result = k->count++;
    }
    k->kinds[result] = (u8)kind;
    return result;
}

u32 constant_integer(Checker *c, Int128 value) {
    u32 result = constant_add(c, CONSTANT_INTEGER);
    c->program->constants.integers[result] = value;
    return result;
}

u32 constant_float(Checker *c, double value) {
    u32 result = constant_add(c, CONSTANT_FLOAT);
    c->program->constants.floats[result] = value;
    return result;
}

u32 constant_boolean(Checker *c, bool value) {
    u32 result = constant_add(c, CONSTANT_BOOLEAN);
    c->program->constants.integers[result] = int128_from_u64(value ? 1 : 0);
    return result;
}

u32 constant_bytes(Checker *c, Text value) {
    u32 result = constant_add(c, CONSTANT_BYTES);
    c->program->constants.strings[result] = value;
    return result;
}

u32 constant_string(Checker *c, Text value) {
    u32 result = constant_add(c, CONSTANT_STRING);
    c->program->constants.strings[result] = value;
    return result;
}

// A table of names: open addressing; a slot holds an entity + 1.
static bool table_insert_hashed(Checker *c, u32 *slots, u32 capacity, u32 entity, u32 hash) {
    Text name = c->program->entities.names[entity];
    u32 mask = capacity - 1;
    u32 slot = hash & mask;
    bool result = true;
    bool done = false;
    while (!done) {
        u32 held = slots[slot];
        if (held == 0) {
            slots[slot] = entity + 1;
            done = true;
        } else if (text_equal(c->program->entities.names[held - 1], name)) {
            result = false;
            done = true;
        } else {
            slot = (slot + 1) & mask;
        }
    }
    return result;
}

bool table_insert(Checker *c, u32 *slots, u32 capacity, u32 entity) {
    return table_insert_hashed(c, slots, capacity, entity, text_hash(c->program->entities.names[entity]));
}

static u32 table_find_hashed(Checker *c, u32 *slots, u32 capacity, Text name, u32 hash) {
    u32 mask = capacity - 1;
    u32 slot = hash & mask;
    u32 result = 0;
    bool done = false;
    while (!done) {
        u32 held = slots[slot];
        if (held == 0) {
            done = true;
        } else if (text_equal(c->program->entities.names[held - 1], name)) {
            result = held;
            done = true;
        } else {
            slot = (slot + 1) & mask;
        }
    }
    return result;
}

static u32 table_find(Checker *c, u32 *slots, u32 capacity, Text name) {
    return table_find_hashed(c, slots, capacity, name, text_hash(name));
}

u32 module_lookup(Checker *c, u32 module, Text name) {
    u32 result = 0;
    if (c->module_capacities[module] > 0) result = table_find(c, c->module_slots[module], c->module_capacities[module], name);
    return result;
}

// Gives the entity + 1, or 0: the locals, the imports of the file, its
// source module, then the language.
u32 scope_lookup(Checker *c, Text name) {
    u32 result = 0;
    for (u32 i = c->local_count; i > c->local_first && result == 0; i--) {
        u32 entity = c->locals[i - 1];
        if (text_equal(c->program->entities.names[entity], name)) result = entity + 1;
    }
    u32 file = c->current_file;
    for (u32 i = 0; i < c->file_import_counts[file] && result == 0; i++) {
        u32 entity = c->imports.items[c->file_import_firsts[file] + i];
        if (text_equal(c->program->entities.names[entity], name)) result = entity + 1;
    }
    if (result == 0) {
        u32 hash = text_hash(name);
        u32 module = c->source->file_modules[file];
        bool unshadowed = !c->file_shadows_universe[file] && !c->module_shadows_universe[module];
        if (unshadowed) result = table_find_hashed(c, c->universe_slots, c->universe_capacity, name, hash);
        // @(private="file"): the table of the file, before its source module.
        if (result == 0 && c->file_slots[file] != NULL) result = table_find_hashed(c, c->file_slots[file], c->file_capacities[file], name, hash);
        if (result == 0 && c->module_capacities[module] > 0) result = table_find_hashed(c, c->module_slots[module], c->module_capacities[module], name, hash);
        if (result == 0 && !unshadowed) result = table_find_hashed(c, c->universe_slots, c->universe_capacity, name, hash);
        if (result == 0 && c->source->prelude_module != 0 && c->module_capacities[c->source->prelude_module] > 0) {
            result = table_find_hashed(c, c->module_slots[c->source->prelude_module], c->module_capacities[c->source->prelude_module], name, hash);
        }
    }
    return result;
}

void scope_declare_local(Checker *c, u32 entity, u32 node) {
    Text name = c->program->entities.names[entity];
    // "_" declares nothing.
    if (!text_equal(name, TEXT("_"))) {
        bool twice = false;
        for (u32 i = c->local_count; i > c->procedure_first_local && !twice; i--) {
            u32 other = c->locals[i - 1];
            // A name of an inner block shadows; the marker of a block is the
            // entity 0, which has no name.
            if (other == 0) break;
            // x := x: a local of the body takes the name of a parameter, as Odin.
            bool shadows = (c->program->entities.flags[other] & ENTITY_PARAMETER) && !(c->program->entities.flags[entity] & (ENTITY_PARAMETER | ENTITY_RESULT));
            if (text_equal(c->program->entities.names[other], name) && !shadows) twice = true;
        }
        if (twice) {
            error_at(c, node, "a declaration of this block has this name already");
        } else {
            if (c->local_count == c->local_capacity) fault_stop(__FILE__, __LINE__, "the local scopes passed their bound");
            c->locals[c->local_count++] = entity;
        }
    }
}

static void universe_add(Checker *c, Entity_Kind kind, const char *name, u32 type, u32 constant, u32 builtin) {
    u32 entity = entity_add(c, kind, text_of_c(name), 0);
    Entities *e = &c->program->entities;
    e->states[entity] = ENTITY_RESOLVED;
    e->types[entity] = type;
    e->constants[entity] = constant;
    e->procedures[entity] = builtin;
    table_insert(c, c->universe_slots, c->universe_capacity, entity);
}

static void universe_create(Checker *c) {
    static const u32 type_names[] = {
        TYPE_BOOL, TYPE_B8, TYPE_B16, TYPE_B32, TYPE_B64, TYPE_I8, TYPE_I16, TYPE_I32, TYPE_I64, TYPE_I128,
        TYPE_U8, TYPE_U16, TYPE_U32, TYPE_U64, TYPE_U128, TYPE_INT, TYPE_UINT, TYPE_UINTPTR, TYPE_RUNE,
        TYPE_F32, TYPE_F64, TYPE_RAWPTR, TYPE_STRING, TYPE_CSTRING, TYPE_ANY,
    };
    for (u32 i = 0; i < COUNT_OF(type_names); i++) {
        Text name = c->types->names[type_names[i]];
        u32 entity = entity_add(c, ENTITY_TYPE, name, 0);
        c->program->entities.states[entity] = ENTITY_RESOLVED;
        c->program->entities.types[entity] = type_names[i];
        table_insert(c, c->universe_slots, c->universe_capacity, entity);
    }
    universe_add(c, ENTITY_CONSTANT, "true", TYPE_UNTYPED_BOOLEAN, constant_boolean(c, true), 0);
    universe_add(c, ENTITY_CONSTANT, "false", TYPE_UNTYPED_BOOLEAN, constant_boolean(c, false), 0);
    universe_add(c, ENTITY_NIL, "nil", TYPE_UNTYPED_NIL, 0, 0);
    static const struct {
        const char *name;
        Builtin builtin;
    } builtins[] = {
        {"len", BUILTIN_LEN}, {"cap", BUILTIN_CAP}, {"size_of", BUILTIN_SIZE_OF}, {"align_of", BUILTIN_ALIGN_OF},
        {"offset_of", BUILTIN_OFFSET_OF}, {"type_of", BUILTIN_TYPE_OF}, {"min", BUILTIN_MIN}, {"max", BUILTIN_MAX},
        {"abs", BUILTIN_ABS}, {"clamp", BUILTIN_CLAMP}, {"raw_data", BUILTIN_RAW_DATA}, {"card", BUILTIN_CARD},
        {"assert", BUILTIN_ASSERT}, {"panic", BUILTIN_PANIC}, {"unreachable", BUILTIN_UNREACHABLE},
        // The names of Odin: ensure stays in each mode, as assert does here;
        // the contextless forms trap with no handler in a contextless procedure, as these do.
        {"ensure", BUILTIN_ASSERT}, {"ensure_contextless", BUILTIN_ASSERT}, {"assert_contextless", BUILTIN_ASSERT},
        {"panic_contextless", BUILTIN_PANIC},
        {"context_default", BUILTIN_CONTEXT_DEFAULT}, {"enum_valid", BUILTIN_ENUM_VALID}, {"typeid_of", BUILTIN_TYPEID_OF},
        {"read", BUILTIN_READ}, {"write", BUILTIN_WRITE}, {"select", BUILTIN_SELECT}, {"reduce", BUILTIN_REDUCE}, {"bits", BUILTIN_BITS},
        // copy_slice and copy_from_string: the names of Odin for the two forms of copy.
        {"copy", BUILTIN_COPY}, {"copy_slice", BUILTIN_COPY}, {"copy_from_string", BUILTIN_COPY},
    };
    for (u32 i = 0; i < COUNT_OF(builtins); i++) universe_add(c, ENTITY_BUILTIN, builtins[i].name, TYPE_INVALID, 0, builtins[i].builtin);
    // Atomic_Memory_Order: its values are the orders of ir.h, available to Atomic(T) and base:intrinsics.
    static const char *const orders[] = {"Relaxed", "Consume", "Acquire", "Release", "Acq_Rel", "Seq_Cst"};
    Types *types = c->types;
    u32 order = type_new(types, KIND_ENUM);
    types->names[order] = TEXT("Atomic_Memory_Order");
    types->bases[order] = TYPE_INT;
    types->sizes[order] = 8;
    types->aligns[order] = 8;
    types->flags[order] = TYPE_FLAG_SIGNED;
    u32 first = type_fields_next(types);
    for (u32 i = 0; i < COUNT_OF(orders); i++) {
        u32 f = type_field_add(types, text_of_c(orders[i]), order);
        types->field_values[f] = int128_from_u64(i);
    }
    types->field_firsts[order] = first;
    types->field_counts[order] = COUNT_OF(orders);
    c->program->order_type = order;
    universe_add(c, ENTITY_TYPE, "Atomic_Memory_Order", order, 0, 0);
}

// The scope of "base:compiler": the procedures of the build program.
static void compiler_module_create(Checker *c, u32 module) {
    static const struct {
        const char *name;
        Builtin builtin;
    } procedures[] = {
        {"workspace_create", BUILTIN_HOST_WORKSPACE_CREATE},
        {"workspace_compile", BUILTIN_HOST_WORKSPACE_COMPILE},
        {"output_image", BUILTIN_HOST_OUTPUT_IMAGE},
        {"output_rebases", BUILTIN_HOST_OUTPUT_REBASES},
        {"procedure_place", BUILTIN_HOST_PROCEDURE_PLACE},
        {"output_rodata_start", BUILTIN_HOST_RODATA_START},
        {"output_data_start", BUILTIN_HOST_DATA_START},
        {"output_context_place", BUILTIN_HOST_CONTEXT_PLACE},
        {"bytes_new", BUILTIN_HOST_BYTES_NEW},
        {"output_write", BUILTIN_HOST_OUTPUT_WRITE},
        {"workspace_check", BUILTIN_HOST_WORKSPACE_CHECK},
        {"declaration_count", BUILTIN_HOST_DECLARATION_COUNT},
        {"declaration_name", BUILTIN_HOST_DECLARATION_NAME},
        {"declaration_kind", BUILTIN_HOST_DECLARATION_KIND},
        {"declaration_type", BUILTIN_HOST_DECLARATION_TYPE},
        {"declaration_attribute", BUILTIN_HOST_DECLARATION_ATTRIBUTE},
        {"code_add", BUILTIN_HOST_CODE_ADD},
        {"workspace_begin", BUILTIN_HOST_WORKSPACE_BEGIN},
        {"message_next", BUILTIN_HOST_MESSAGE_NEXT},
        {"message_declaration", BUILTIN_HOST_MESSAGE_DECLARATION},
        {"message_phase", BUILTIN_HOST_MESSAGE_PHASE},
        {"workspace_failed", BUILTIN_HOST_WORKSPACE_FAILED},
        {"message_checked", BUILTIN_HOST_MESSAGE_CHECKED},
        {"procedure_count", BUILTIN_HOST_PROCEDURE_COUNT},
        {"procedure_name", BUILTIN_HOST_PROCEDURE_NAME},
        {"procedure_start", BUILTIN_HOST_PROCEDURE_START},
        {"procedure_size", BUILTIN_HOST_PROCEDURE_SIZE},
        {"global_place", BUILTIN_HOST_GLOBAL_PLACE},
        {"declaration_module", BUILTIN_HOST_DECLARATION_MODULE},
        {"foreign_count", BUILTIN_HOST_FOREIGN_COUNT},
        {"foreign_name", BUILTIN_HOST_FOREIGN_NAME},
        {"foreign_place", BUILTIN_HOST_FOREIGN_PLACE},
        {"procedure_is_foreign", BUILTIN_HOST_PROCEDURE_IS_FOREIGN},
        {"output_code_references", BUILTIN_HOST_OUTPUT_CODE_REFERENCES},
    };
    c->module_capacities[module] = 128;
    c->module_slots[module] = ARENA_PUSH_ARRAY(c->arena, u32, 128);
    for (u32 i = 0; i < COUNT_OF(procedures); i++) {
        u32 entity = entity_add(c, ENTITY_BUILTIN, text_of_c(procedures[i].name), 0);
        c->program->entities.states[entity] = ENTITY_RESOLVED;
        c->program->entities.procedures[entity] = procedures[i].builtin;
        table_insert(c, c->module_slots[module], 128, entity);
    }
}

// The scope of the source module "base:intrinsics": built-in procedures.
static void intrinsics_create(Checker *c, u32 first) {
    Source *s = c->source;
    for (u32 module = first; module < s->module_count; module++) {
        if (!s->module_intrinsic[module]) continue;
        if (text_equal(s->module_paths[module], TEXT("base:compiler"))) {
            compiler_module_create(c, module);
            continue;
        }
        static const struct {
            const char *name;
            Builtin builtin;
        } intrinsics[] = {
            {"type_is_integer", BUILTIN_TYPE_IS_INTEGER},
            {"type_is_numeric", BUILTIN_TYPE_IS_NUMERIC},
            {"type_is_float", BUILTIN_TYPE_IS_FLOAT},
            {"type_is_unsigned", BUILTIN_TYPE_IS_UNSIGNED},
            {"type_is_signed", BUILTIN_TYPE_IS_SIGNED},
            {"type_is_boolean", BUILTIN_TYPE_IS_BOOLEAN},
            {"type_is_enum", BUILTIN_TYPE_IS_ENUM},
            {"type_is_struct", BUILTIN_TYPE_IS_STRUCT},
            {"type_is_union", BUILTIN_TYPE_IS_UNION},
            {"type_is_bit_set", BUILTIN_TYPE_IS_BIT_SET},
            {"type_is_pointer", BUILTIN_TYPE_IS_POINTER},
            {"type_is_multi_pointer", BUILTIN_TYPE_IS_MULTI_POINTER},
            {"type_is_slice", BUILTIN_TYPE_IS_SLICE},
            {"type_is_array", BUILTIN_TYPE_IS_ARRAY},
            {"type_is_string", BUILTIN_TYPE_IS_STRING},
            {"type_is_proc", BUILTIN_TYPE_IS_PROC},
            {"type_is_ordered", BUILTIN_TYPE_IS_ORDERED},
            {"type_is_simd_vector", BUILTIN_TYPE_IS_SIMD_VECTOR},
            {"type_is_simple_compare", BUILTIN_TYPE_IS_SIMPLE_COMPARE},
            {"type_struct_has_implicit_padding", BUILTIN_TYPE_STRUCT_HAS_IMPLICIT_PADDING},
            {"type_proc_parameter_count", BUILTIN_TYPE_PROC_PARAM_COUNT},
            {"type_proc_return_count", BUILTIN_TYPE_PROC_RETURN_COUNT},
            {"type_proc_parameter_type", BUILTIN_TYPE_PROC_PARAM_TYPE},
            {"type_elem_type", BUILTIN_TYPE_ELEM_TYPE},
            {"atomic_load", BUILTIN_ATOMIC_LOAD}, {"atomic_load_explicit", BUILTIN_ATOMIC_LOAD},
            {"atomic_store", BUILTIN_ATOMIC_STORE}, {"atomic_store_explicit", BUILTIN_ATOMIC_STORE},
            {"atomic_add", BUILTIN_ATOMIC_ADD}, {"atomic_add_explicit", BUILTIN_ATOMIC_ADD},
            {"atomic_sub", BUILTIN_ATOMIC_SUBTRACT}, {"atomic_sub_explicit", BUILTIN_ATOMIC_SUBTRACT},
            {"atomic_and", BUILTIN_ATOMIC_AND}, {"atomic_and_explicit", BUILTIN_ATOMIC_AND},
            {"atomic_or", BUILTIN_ATOMIC_OR}, {"atomic_or_explicit", BUILTIN_ATOMIC_OR},
            {"atomic_xor", BUILTIN_ATOMIC_XOR}, {"atomic_xor_explicit", BUILTIN_ATOMIC_XOR},
            {"atomic_nand", BUILTIN_ATOMIC_NAND}, {"atomic_nand_explicit", BUILTIN_ATOMIC_NAND},
            {"atomic_exchange", BUILTIN_ATOMIC_EXCHANGE}, {"atomic_exchange_explicit", BUILTIN_ATOMIC_EXCHANGE},
            {"atomic_compare_exchange_strong", BUILTIN_ATOMIC_CAS}, {"atomic_compare_exchange_strong_explicit", BUILTIN_ATOMIC_CAS},
            {"atomic_compare_exchange_weak", BUILTIN_ATOMIC_CAS}, {"atomic_compare_exchange_weak_explicit", BUILTIN_ATOMIC_CAS},
            {"atomic_thread_fence", BUILTIN_ATOMIC_THREAD_FENCE}, {"atomic_signal_fence", BUILTIN_ATOMIC_SIGNAL_FENCE},
            {"volatile_load", BUILTIN_VOLATILE_LOAD}, {"volatile_store", BUILTIN_VOLATILE_STORE},
            {"read_cycle_counter", BUILTIN_READ_CYCLE_COUNTER}, {"x86_cpuid", BUILTIN_CPUID},
            {"x86_xgetbv", BUILTIN_XGETBV}, {"x86_rdrand", BUILTIN_RDRAND}, {"x86_rdseed", BUILTIN_RDSEED},
            {"x86_in_8", BUILTIN_X86_IN_8}, {"x86_in_16", BUILTIN_X86_IN_16}, {"x86_in_32", BUILTIN_X86_IN_32},
            {"x86_out_8", BUILTIN_X86_OUT_8}, {"x86_out_16", BUILTIN_X86_OUT_16}, {"x86_out_32", BUILTIN_X86_OUT_32},
            {"x86_rdmsr", BUILTIN_X86_RDMSR}, {"x86_wrmsr", BUILTIN_X86_WRMSR}, {"x86_xsetbv", BUILTIN_X86_XSETBV},
            {"x86_read_cr", BUILTIN_X86_READ_CR}, {"x86_write_cr", BUILTIN_X86_WRITE_CR},
            {"x86_read_dr", BUILTIN_X86_READ_DR}, {"x86_write_dr", BUILTIN_X86_WRITE_DR},
            {"x86_cli", BUILTIN_X86_CLI}, {"x86_sti", BUILTIN_X86_STI}, {"x86_stac", BUILTIN_X86_STAC}, {"x86_clac", BUILTIN_X86_CLAC},
            {"x86_invlpg", BUILTIN_X86_INVLPG}, {"x86_clflush", BUILTIN_X86_CLFLUSH}, {"x86_lidt", BUILTIN_X86_LIDT},
            {"x86_ltr", BUILTIN_X86_LTR}, {"x86_gs_load", BUILTIN_X86_GS_LOAD}, {"x86_div", BUILTIN_X86_DIV},
            {"x86_rep_movsb", BUILTIN_X86_REP_MOVSB},
            {"trap", BUILTIN_TRAP}, {"debug_trap", BUILTIN_DEBUG_TRAP}, {"syscall", BUILTIN_SYSCALL},
            {"ptr_offset", BUILTIN_PTR_OFFSET}, {"ptr_sub", BUILTIN_PTR_SUB},
            {"simd_add", BUILTIN_SIMD_ADD},
            {"simd_sub", BUILTIN_SIMD_SUB},
            {"simd_mul", BUILTIN_SIMD_MUL},
            {"simd_div", BUILTIN_SIMD_DIV},
            {"simd_rem", BUILTIN_SIMD_REM},
            {"simd_and", BUILTIN_SIMD_AND},
            {"simd_or", BUILTIN_SIMD_OR},
            {"simd_xor", BUILTIN_SIMD_XOR},
            {"simd_and_not", BUILTIN_SIMD_AND_NOT},
            {"simd_shl", BUILTIN_SIMD_SHL},
            {"simd_shr", BUILTIN_SIMD_SHR},
            {"simd_neg", BUILTIN_SIMD_NEG},
            {"simd_abs", BUILTIN_SIMD_ABS},
            {"simd_min", BUILTIN_SIMD_MIN},
            {"simd_max", BUILTIN_SIMD_MAX},
            {"simd_clamp", BUILTIN_SIMD_CLAMP},
            {"simd_lanes_eq", BUILTIN_SIMD_LANES_EQ},
            {"simd_lanes_ne", BUILTIN_SIMD_LANES_NE},
            {"simd_lanes_lt", BUILTIN_SIMD_LANES_LT},
            {"simd_lanes_le", BUILTIN_SIMD_LANES_LE},
            {"simd_lanes_gt", BUILTIN_SIMD_LANES_GT},
            {"simd_lanes_ge", BUILTIN_SIMD_LANES_GE},
            {"simd_extract", BUILTIN_SIMD_EXTRACT},
            {"simd_replace", BUILTIN_SIMD_REPLACE},
            {"simd_reduce_add_ordered", BUILTIN_SIMD_REDUCE_ADD},
            {"simd_reduce_mul_ordered", BUILTIN_SIMD_REDUCE_MUL},
            {"simd_reduce_min", BUILTIN_SIMD_REDUCE_MIN},
            {"simd_reduce_max", BUILTIN_SIMD_REDUCE_MAX},
            {"simd_reduce_and", BUILTIN_SIMD_REDUCE_AND},
            {"simd_reduce_or", BUILTIN_SIMD_REDUCE_OR},
            {"simd_reduce_xor", BUILTIN_SIMD_REDUCE_XOR},
            {"simd_shuffle", BUILTIN_SIMD_SHUFFLE},
            {"simd_select", BUILTIN_SIMD_SELECT},
            {"simd_saturating_add", BUILTIN_SIMD_SATURATING_ADD},
            {"simd_saturating_sub", BUILTIN_SIMD_SATURATING_SUB},
            // The newer names of Odin for the bitwise operations on lanes.
            {"simd_bit_and", BUILTIN_SIMD_AND},
            {"simd_bit_or", BUILTIN_SIMD_OR},
            {"simd_bit_xor", BUILTIN_SIMD_XOR},
            {"simd_bit_and_not", BUILTIN_SIMD_AND_NOT},
            {"simd_extract_msbs", BUILTIN_SIMD_EXTRACT_MSBS},
            {"mem_copy", BUILTIN_MEM_COPY},
            {"mem_copy_non_overlapping", BUILTIN_MEM_COPY_NON_OVERLAPPING},
            {"mem_zero", BUILTIN_MEM_ZERO},
            {"mem_zero_volatile", BUILTIN_MEM_ZERO_VOLATILE},
            {"unaligned_load", BUILTIN_UNALIGNED_LOAD},
            {"unaligned_store", BUILTIN_UNALIGNED_STORE},
            {"cpu_relax", BUILTIN_CPU_RELAX},
            {"has_target_feature", BUILTIN_HAS_TARGET_FEATURE},
            {"count_ones", BUILTIN_COUNT_ONES},
            {"count_trailing_zeros", BUILTIN_COUNT_TRAILING_ZEROS},
            {"count_leading_zeros", BUILTIN_COUNT_LEADING_ZEROS},
            {"byte_swap", BUILTIN_BYTE_SWAP},
            {"sqrt", BUILTIN_SQRT},
            {"overflow_add", BUILTIN_OVERFLOW_ADD},
            {"overflow_sub", BUILTIN_OVERFLOW_SUB},
            {"overflow_mul", BUILTIN_OVERFLOW_MUL},
        };
        c->module_capacities[module] = 256;
        c->module_slots[module] = ARENA_PUSH_ARRAY(c->arena, u32, 256);
        for (u32 i = 0; i < COUNT_OF(intrinsics); i++) {
            u32 entity = entity_add(c, ENTITY_BUILTIN, text_of_c(intrinsics[i].name), 0);
            c->program->entities.states[entity] = ENTITY_RESOLVED;
            c->program->entities.procedures[entity] = intrinsics[i].builtin;
            table_insert(c, c->module_slots[module], 256, entity);
        }
        // Atomic_Memory_Order: shared with universe so both Atomic(T) and intrinsics use one type.
        u32 order = c->program->order_type;
        u32 entity = entity_add(c, ENTITY_TYPE, c->types->names[order], 0);
        c->program->entities.states[entity] = ENTITY_RESOLVED;
        c->program->entities.types[entity] = order;
        table_insert(c, c->module_slots[module], 256, entity);
    }
}

u32 procedure_register(Checker *c, u32 node, u32 entity, u32 type) {
    Program *program = c->program;
    u32 result = NO_PROCEDURE;
    if (c->rechecking && !c->speculative) {
        // A unit that checks again after a wait: a literal takes back the
        // procedure that its first check made, so no copy of it stays. Its
        // node names it; a local constant has a new entity at each check.
        // The instances of a polymorphic procedure share its node: each one
        // is new, and its key finds an old one before this.
        bool instance = entity != 0 && (program->entities.flags[entity] & ENTITY_POLYMORPHIC) != 0;
        for (u32 p = program->procedure_count; p > 0 && result == NO_PROCEDURE && !instance; p--) {
            if (program->procedure_nodes[p - 1] == node && program->procedure_snapshots[p - 1] == NULL) result = p - 1;
        }
        if (result != NO_PROCEDURE) {
            c->procedure_done[result] = 0;
            c->procedure_complete[result] = 0;
            c->procedure_waiting[result] = 0;
            program->procedure_imports[result] = 0;
            program->procedure_asms[result] = NULL;
            program->procedure_context_uses[result] = 0;
            program->procedure_context_pushes[result] = 0;
        }
    }
    if (result != NO_PROCEDURE) {
        // Taken back.
        program->procedure_nodes[result] = node;
        program->procedure_entities[result] = entity;
        program->procedure_types[result] = type;
    } else if (c->speculative) {
        // Registering a new procedure mutates shared program tables, so fail
        // speculation without touching the sentinel slot from worker threads.
        speculation_fail();
        result = program->procedure_capacity - 1;
    } else {
        if (program->procedure_count == program->procedure_capacity - 1) fault_stop(__FILE__, __LINE__, "the procedures passed their bound");
        result = program->procedure_count++;
        program->procedure_nodes[result] = node;
        program->procedure_entities[result] = entity;
        program->procedure_types[result] = type;
    }
    return result;
}

// A procedure type node to a type: the parameters, then the results.
u32 check_procedure_type(Checker *c, u32 node) {
    Source *s = c->source;
    Types *types = c->types;
    u32 fields_record = s->node_a[node];
    u32 convention = record_field(s, fields_record, 0);
    u32 parameters = record_field(s, fields_record, 1);
    u32 results = record_field(s, fields_record, 2);
    u32 flags = record_field(s, fields_record, 3);
    u8 call_form = CALL_FORM_DEFAULT;
    if (convention != 0) {
        Text text = token_text(s, convention);
        // The names of Odin for System V on x86-64 are one form here.
        if (text_equal(text, TEXT("\"c\"")) || text_equal(text, TEXT("\"cdecl\"")) || text_equal(text, TEXT("\"system\"")) || text_equal(text, TEXT("\"sysv\""))) call_form = CALL_FORM_C;
        else if (text_equal(text, TEXT("\"contextless\""))) call_form = CALL_FORM_CONTEXTLESS;
        else if (text_equal(text, TEXT("\"win64\""))) call_form = CALL_FORM_WIN64;
        else if (!text_equal(text, TEXT("\"odin\"")) && !text_equal(text, TEXT("\"formula\""))) error_at(c, node, "this call form is unknown: formula knows \"odin\", \"formula\", \"contextless\", \"win64\", and \"c\" with its names \"cdecl\", \"system\" and \"sysv\"");
    }
    // Check the types first: a field type can be a procedure type, whose
    // own fields must not come between the fields of this one.
    u32 parameter_field_count = list_count(s, parameters);
    u32 default_buf[16];
    Temp scratch = {0};
    u32 *default_constants = NULL;
    if (parameter_field_count > 16) {
        scratch = scratch_begin(&c->arena, 1);
        default_constants = ARENA_PUSH_ARRAY(scratch.arena, u32, parameter_field_count);
    } else if (parameter_field_count > 0) {
        default_constants = default_buf;
    }
    u32 lists[2] = {parameters, results};
    for (u32 l = 0; l < 2; l++) {
        for (u32 i = 0; i < list_count(s, lists[l]); i++) {
            u32 field = list_items(s, lists[l])[i];
            u32 field_record = s->node_a[field];
            u32 type_node = record_field(s, field_record, 2);
            u32 default_node = record_field(s, field_record, 3);
            u32 type = TYPE_INVALID;
            u32 default_constant = 0;
            if (type_node != 0 && (record_field(s, field_record, 0) & FIELD_VARIADIC)) {
                // ..T: the parameter is a slice of the arguments from its place on.
                u32 element = check_type(c, s->node_a[type_node]);
                type = element == TYPE_INVALID ? TYPE_INVALID : type_slice(types, element);
            } else if (type_node != 0) {
                type = check_type(c, type_node);
            } else if (default_node != 0) {
                bool saved_default = c->in_default_parameter;
                c->in_default_parameter = true;
                Operand value = check_expression(c, default_node, TYPE_INVALID);
                c->in_default_parameter = saved_default;
                type = type_default(types, value.type);
                bool aggregate = (value.mode == MODE_VALUE && (constant_tree(c, default_node) || names_procedure(c, default_node))) ||
                                 (value.mode == MODE_VARIABLE && names_global_variable(c, default_node));
                if (value.mode != MODE_CONSTANT && !aggregate && !is_caller_location(s, default_node) && !is_context_default(s, default_node)) error_at(c, default_node, "a default value is a constant");
                else if (value.mode == MODE_CONSTANT) default_constant = value.constant + 1;
            }
            if (type_node != 0 && default_node != 0) {
                // The default takes the type of the parameter.
                bool saved_default = c->in_default_parameter;
                c->in_default_parameter = true;
                Operand value = check_expression(c, default_node, type);
                c->in_default_parameter = saved_default;
                bool is_nil = value.mode == MODE_VALUE && value.type == TYPE_UNTYPED_NIL;
                // A record or an array of constants is a constant too, as in Odin: {}, Rule{...}, or a name of one.
                bool aggregate = (value.mode == MODE_VALUE && (constant_tree(c, default_node) || names_procedure(c, default_node))) ||
                                 (value.mode == MODE_VARIABLE && names_global_variable(c, default_node));
                if (aggregate) convert_to(c, default_node, &value, type, "the default value has the type");
                else if (is_context_default(s, default_node)) convert_to(c, default_node, &value, type, "the default value has the type");
                else if (value.mode != MODE_CONSTANT && !is_nil && !is_caller_location(s, default_node)) error_at(c, default_node, "a default value is a constant");
                else if (value.mode == MODE_CONSTANT || is_nil) {
                    convert_to(c, default_node, &value, type, "the default value has the type");
                    if (value.mode == MODE_CONSTANT) default_constant = value.constant + 1;
                }
            }
            if (l == 0) default_constants[i] = default_constant;
            c->program->node_types[field] = type;
        }
    }
    u32 first = type_fields_next(types);
    u32 counts[2] = {0, 0};
    u8 type_flags = (flags & PROCEDURE_DIVERGING) ? TYPE_FLAG_DIVERGING : 0;
    for (u32 l = 0; l < 2; l++) {
        for (u32 i = 0; i < list_count(s, lists[l]); i++) {
            u32 field = list_items(s, lists[l])[i];
            u32 field_record = s->node_a[field];
            u32 field_flags = record_field(s, field_record, 0);
            // $T: typeid and $N: int are no parameters of an instance.
            if (c->skip_compile_time_parameters && (field_flags & FIELD_POLYMORPHIC_NAME)) continue;
            u32 names = record_field(s, field_record, 1);
            u32 type = c->program->node_types[field];
            if (field_flags & FIELD_VARIADIC) type_flags |= TYPE_FLAG_VARIADIC;
            u32 name_count = list_count(s, names);
            for (u32 n = 0; n < (name_count == 0 ? 1 : name_count); n++) {
                Text name = name_count == 0 ? (Text){NULL, 0} : token_text(s, s->node_tokens[list_items(s, names)[n]]);
                u32 f = type_field_add(types, name, type);
                types->field_nodes[f] = record_field(s, field_record, 3);
                // Save the evaluated constant per procedure type so polymorphic
                // instantiations do not overwrite each other's shared default node.
                if (l == 0 && default_constants[i] != 0) types->field_values[f].low = default_constants[i];
                types->field_flags[f] = field_flags & (FIELD_USING | FIELD_VARIADIC | FIELD_ANY_INT | FIELD_BY_POINTER | FIELD_NO_ALIAS);
                counts[l]++;
            }
        }
    }
    if (parameter_field_count > 16) scratch_end(scratch);
    // The Microsoft convention returns one value: several results have no place there.
    if (call_form == CALL_FORM_WIN64 && counts[1] > 1) error_at(c, node, "a procedure of the form \"win64\" has at most one result");
    u32 result = type_procedure(types, first, counts[0], counts[1], type_flags, call_form);
    return result;
}

static u32 check_enum_type(Checker *c, u32 node) {
    Source *s = c->source;
    Types *types = c->types;
    u32 backing = s->node_a[node] != 0 ? check_type(c, s->node_a[node]) : TYPE_INT;
    if (!type_is_integer(types, backing)) error_with_type(c, node, "the backing type of an enumeration is an integer type, not", backing);
    u32 result = type_new(types, KIND_ENUM);
    types->bases[result] = backing;
    types->sizes[result] = types->sizes[backing];
    types->aligns[result] = types->aligns[backing];
    types->flags[result] = types->flags[backing] & TYPE_FLAG_SIGNED;
    u32 members = s->node_b[node];
    Int128 next = int128_from_u64(0);
    // The members go after the fields of any type that their values make.
    u32 member_count = list_count(s, members);
    Int128 values[1];
    (void)values;
    u32 first = type_fields_next(types);
    for (u32 i = 0; i < member_count; i++) type_field_add(types, (Text){NULL, 0}, result);
    types->field_firsts[result] = first;
    types->field_counts[result] = member_count;
    u32 saved_enum_type = c->current_enum_type;
    c->current_enum_type = result;
    for (u32 i = 0; i < member_count; i++) {
        u32 member = list_items(s, members)[i];
        u32 name_node = member;
        if (s->node_kinds[member] == NODE_FIELD_VALUE) {
            name_node = s->node_a[member];
            Operand value = check_expression(c, s->node_b[member], backing);
            if (value.mode != MODE_CONSTANT || c->program->constants.kinds[value.constant] != CONSTANT_INTEGER) {
                error_at(c, s->node_b[member], "the value of a member is an integer constant");
            } else {
                if (types->kinds[value.type] == KIND_ENUM) value.type = backing;
                convert_to(c, s->node_b[member], &value, backing, "a member of the enumeration");
                next = c->program->constants.integers[value.constant];
            }
        }
        if (s->node_kinds[name_node] != NODE_NAME) {
            error_at(c, member, "a member of an enumeration is a name");
        } else {
            Text name = token_text(s, s->node_tokens[name_node]);
            for (u32 j = 0; j < i; j++) {
                if (text_equal(types->field_names[first + j], name)) error_at(c, name_node, "two members have this name");
            }
            types->field_names[first + i] = name;
            types->field_values[first + i] = next;
            types->field_nodes[first + i] = member;
        }
        next = int128_add(next, int128_from_u64(1));
    }
    c->current_enum_type = saved_enum_type;
    return result;
}

static void drain_deferred_records(Checker *c) {
    if (c->record_depth != 0 || c->draining_deferred || (c->deferred_records.count == 0 && c->deferred_arrays.count == 0 && c->deferred_relayouts.count == 0)) return;
    c->draining_deferred = true;
    u32 saved_pointer_depth = c->pointer_depth;
    c->pointer_depth = 0;
    for (u32 i = 0; i < c->deferred_records.count; i++) {
        u32 deferred = c->deferred_records.items[i];
        if (c->program->entities.states[deferred] == ENTITY_UNRESOLVED) {
            resolve_entity(c, deferred);
        }
    }
    c->deferred_records.count = 0;
    Types *types = c->types;
    for (u32 i = 0; i < c->deferred_arrays.count; i++) {
        u32 arr = c->deferred_arrays.items[i];
        u32 elem = types->elements[arr];
        if (types->kinds[arr] == KIND_ARRAY) {
            types->sizes[arr] = types->sizes[elem] * types->counts[arr];
            types->aligns[arr] = types->aligns[elem];
        } else if (types->kinds[arr] == KIND_SOA) {
            if (types->counts[arr] == 0) {
                types->sizes[arr] = 8 * ((u64)types->field_counts[elem] + 1);
            } else {
                u32 fields = types->field_counts[elem];
                u32 align = 1;
                u64 end = 0;
                for (u32 f = 0; f < fields; f++) {
                    u32 ft = types->field_types[types->field_firsts[elem] + f];
                    if (types->aligns[ft] > align) align = types->aligns[ft];
                }
                if (fields > 0) {
                    u32 last = types->field_types[types->field_firsts[elem] + fields - 1];
                    end = soa_field_offset(types, arr, fields - 1) + types->sizes[last] * types->counts[arr];
                }
                types->aligns[arr] = align;
                types->sizes[arr] = (end + align - 1) & ~((u64)align - 1);
            }
        }
    }
    c->deferred_arrays.count = 0;
    for (u32 pass = 0; pass < 3; pass++) {
        for (u32 i = 0; i + 1 < c->deferred_relayouts.count; i += 2) {
            u32 rt = c->deferred_relayouts.items[i];
            u32 ra = c->deferred_relayouts.items[i + 1];
            if (types->kinds[rt] == KIND_STRUCT) {
                type_layout_struct(types, rt, ra);
            } else if (types->kinds[rt] == KIND_UNION) {
                type_layout_union(types, rt, ra);
            }
        }
    }
    c->deferred_relayouts.count = 0;
    c->pointer_depth = saved_pointer_depth;
    c->draining_deferred = false;
}

static u32 check_struct_type(Checker *c, u32 node, u32 named) {
    Source *s = c->source;
    Types *types = c->types;
    u32 fields_record = s->node_a[node];
    u32 flags = record_field(s, fields_record, 0);
    u32 polymorphic = record_field(s, fields_record, 1);
    u32 fields = record_field(s, fields_record, 3);
    u32 align_node = record_field(s, fields_record, 4);
    if (polymorphic != 0 && c->instance_depth == 0) error_at(c, node, "a record with parameters is a declaration at the level of the file");
    u8 type_flags = 0;
    if (flags & STRUCT_PACKED) type_flags |= TYPE_FLAG_PACKED;
    if (flags & STRUCT_RAW_UNION) type_flags |= TYPE_FLAG_RAW_UNION;
    u32 saved_pointer_depth = c->pointer_depth;
    c->pointer_depth = 0;
    c->record_depth++;
    // The types of the fields and any #align expression first: they can add
    // fields of their own, which must not come between the fields of this one.
    for (u32 i = 0; i < list_count(s, fields); i++) {
        u32 field = list_items(s, fields)[i];
        u32 type_node = record_field(s, s->node_a[field], 2);
        u32 type = type_node != 0 ? check_type(c, type_node) : TYPE_INVALID;
        if (named != 0 && type == named) error_at(c, type_node, "a record cannot hold itself: hold a pointer to it");
        // A field has no default value, as in Odin: a record starts at zero.
        u32 default_node = record_field(s, s->node_a[field], 3);
        if (default_node != 0) error_at(c, default_node, "a field of a record has no default value: a record starts at zero");
        c->program->node_types[field] = type;
    }
    u32 align = 0;
    if (align_node != 0) {
        Operand value = check_expression(c, align_node, TYPE_INT);
        if (value.mode == MODE_CONSTANT && c->program->constants.kinds[value.constant] == CONSTANT_INTEGER) {
            align = (u32)c->program->constants.integers[value.constant].low;
        }
        if (align == 0 || (align & (align - 1)) != 0) error_at(c, align_node, "#align takes a power of two");
    }
    u32 first = type_fields_next(types);
    u32 count = 0;
    for (u32 i = 0; i < list_count(s, fields); i++) {
        u32 field = list_items(s, fields)[i];
        u32 field_record = s->node_a[field];
        u32 names = record_field(s, field_record, 1);
        for (u32 n = 0; n < list_count(s, names); n++) {
            Text name = token_text(s, s->node_tokens[list_items(s, names)[n]]);
            for (u32 j = 0; j < count; j++) {
                if (text_equal(types->field_names[first + j], name)) error_at(c, list_items(s, names)[n], "two fields have this name");
            }
            u32 f = type_field_add(types, name, c->program->node_types[field]);
            types->field_flags[f] = record_field(s, field_record, 0) & FIELD_USING;
            u32 tag_tok = record_field(s, field_record, 4);
            if (tag_tok != 0) {
                Text raw_tag = token_text(s, tag_tok - 1);
                if (raw_tag.count >= 2 && (raw_tag.bytes[0] == '`' || raw_tag.bytes[0] == '"')) {
                    types->field_tags[f] = (Text){raw_tag.bytes + 1, raw_tag.count - 2};
                }
            }
            // Unnamed structs are interned structurally, so AST node indices
            // must not distinguish identical shapes.
            types->field_nodes[f] = named != 0 ? field : 0;
            count++;
        }
    }
    u32 result = named;
    if (named != 0) {
        types->flags[named] |= type_flags;
        types->field_firsts[named] = first;
        types->field_counts[named] = count;
        type_layout_struct(types, named, align);
        if (c->record_depth >= 1) {
            u32_array_push(c->arena, &c->deferred_relayouts, named);
            u32_array_push(c->arena, &c->deferred_relayouts, align);
        }
    } else {
        result = type_struct(types, first, count, type_flags, align);
    }
    c->record_depth--;
    c->pointer_depth = saved_pointer_depth;
    drain_deferred_records(c);
    return result;
}

static u32 check_union_type(Checker *c, u32 node, u32 result);

void check_record_instance(Checker *c, u32 node, u32 type) {
    if (c->source->node_kinds[node] == NODE_UNION_TYPE) check_union_type(c, node, type);
    else check_struct_type(c, node, type);
}

static u32 check_union_type(Checker *c, u32 node, u32 result) {
    Source *s = c->source;
    Types *types = c->types;
    u32 fields_record = s->node_a[node];
    u32 flags = record_field(s, fields_record, 0);
    u32 variants = record_field(s, fields_record, 3);
    if (record_field(s, fields_record, 1) != 0 && c->instance_depth == 0) error_at(c, node, "a union with parameters is a declaration at the level of the file");
    if (flags & UNION_NO_NIL) types->flags[result] |= TYPE_FLAG_NO_NIL;
    if (flags & UNION_SHARED_NIL) types->flags[result] |= TYPE_FLAG_SHARED_NIL;
    u32 saved_pointer_depth = c->pointer_depth;
    c->pointer_depth = 0;
    c->record_depth++;
    u32 count = list_count(s, variants);
    for (u32 i = 0; i < count; i++) c->program->node_types[list_items(s, variants)[i]] = check_type(c, list_items(s, variants)[i]);
    u32 first = type_fields_next(types);
    for (u32 i = 0; i < count; i++) {
        u32 variant = c->program->node_types[list_items(s, variants)[i]];
        for (u32 j = 0; j < i; j++) {
            if (types->field_types[first + j] == variant) error_at(c, list_items(s, variants)[i], "a union has each variant once");
        }
        type_field_add(types, (Text){NULL, 0}, variant);
    }
    types->field_firsts[result] = first;
    types->field_counts[result] = count;
    type_layout_union(types, result, 0);
    if (c->record_depth >= 1) {
        u32_array_push(c->arena, &c->deferred_relayouts, result);
        u32_array_push(c->arena, &c->deferred_relayouts, 0);
    }
    c->record_depth--;
    c->pointer_depth = saved_pointer_depth;
    drain_deferred_records(c);
    return result;
}

static u64 constant_count(Checker *c, u32 node, bool *ok) {
    Operand value = check_expression(c, node, TYPE_INT);
    u64 result = 0;
    *ok = false;
    if (value.mode == MODE_CONSTANT && c->program->constants.kinds[value.constant] == CONSTANT_INTEGER) {
        Int128 v = c->program->constants.integers[value.constant];
        if (!int128_is_negative(v) && v.high == 0) {
            result = v.low;
            *ok = true;
        }
    }
    if (!*ok) error_at(c, node, "the count is a constant integer, 0 or more");
    return result;
}

// A type expression to its type. A record, a union and an enumeration made
// here have no name; a declaration names them.
static u32 check_type_expression(Checker *c, u32 node, u32 named) {
    Source *s = c->source;
    Types *types = c->types;
    u32 result = TYPE_INVALID;
    switch ((Node_Kind)s->node_kinds[node]) {
    case NODE_POINTER_TYPE: {
        c->pointer_depth++;
        u32 element = check_type(c, s->node_a[node]);
        c->pointer_depth--;
        result = s->node_b[node] != 0 ? type_pointer_volatile(types, element) : type_pointer(types, element);
        break;
    }
    case NODE_MULTI_POINTER_TYPE: {
        c->pointer_depth++;
        u32 element = check_type(c, s->node_a[node]);
        c->pointer_depth--;
        result = s->node_b[node] != 0 ? type_multi_pointer_volatile(types, element) : type_multi_pointer(types, element);
        break;
    }
    case NODE_SLICE_TYPE: {
        c->pointer_depth++;
        u32 element = check_type(c, s->node_a[node]);
        c->pointer_depth--;
        result = type_slice(types, element);
        break;
    }
    case NODE_ARRAY_TYPE: {
        u32 element = check_type(c, s->node_b[node]);
        u32 count_node = s->node_a[node];
        if (count_node == 0) {
            error_at(c, node, "[?]T takes its count from a compound literal");
        } else if ((s->node_kinds[count_node] == NODE_NAME || s->node_kinds[count_node] == NODE_SELECTOR || s->node_kinds[count_node] == NODE_POLYMORPHIC_TYPE) &&
                   check_expression(c, count_node, TYPE_INVALID).mode == MODE_TYPE) {
            // [Enum]T: one element for each value from the least member to the
            // greatest. [$E]T in an instance: E names a type or a constant.
            u32 index_type = c->program->node_types[count_node];
            if (types->kinds[index_type] != KIND_ENUM || types->field_counts[index_type] == 0) {
                error_with_type(c, count_node, "an array indexed by a type takes an enumeration with members, not", index_type);
            } else {
                u32 first = types->field_firsts[index_type];
                Int128 lowest = types->field_values[first];
                Int128 highest = lowest;
                bool is_signed = type_is_signed(types, index_type);
                for (u32 i = 1; i < types->field_counts[index_type]; i++) {
                    if (int128_compare(types->field_values[first + i], lowest, is_signed) < 0) lowest = types->field_values[first + i];
                    if (int128_compare(types->field_values[first + i], highest, is_signed) > 0) highest = types->field_values[first + i];
                }
                u64 count = int128_subtract(highest, lowest).low + 1;
                result = type_array(types, element, count, index_type);
            }
        } else {
            bool ok;
            u64 count = constant_count(c, count_node, &ok);
            if (ok) result = type_array(types, element, count, 0);
        }
        if (c->pointer_depth > 0 && c->record_depth > 0 && result != TYPE_INVALID) {
            u32_array_push(c->arena, &c->deferred_arrays, result);
        }
        break;
    }
    case NODE_BIT_SET_TYPE: {
        // bit_set[Enum], bit_set[low..=high], with an optional backing integer.
        u32 element_node = s->node_a[node];
        u32 backing = s->node_b[node] != 0 ? check_type(c, s->node_b[node]) : 0;
        if (backing != 0 && types->kinds[backing] != KIND_INTEGER) error_with_type(c, s->node_b[node], "the backing type of a bit set is an integer type, not", backing);
        if (s->node_kinds[element_node] == NODE_RANGE) {
            Operand low = check_expression(c, s->node_a[element_node], TYPE_INT);
            Operand high = check_expression(c, s->node_b[element_node], TYPE_INT);
            Constants *k = &c->program->constants;
            if (low.mode != MODE_CONSTANT || high.mode != MODE_CONSTANT) {
                error_at(c, element_node, "the range of a bit set is two constants");
            } else {
                i64 lo = (i64)k->integers[low.constant].low;
                i64 hi = (i64)k->integers[high.constant].low;
                if (s->token_kinds[s->node_tokens[element_node]] == TOKEN_RANGE_HALF) hi -= 1;
                u32 element = !type_is_untyped(types, low.type) ? low.type : TYPE_INT;
                if (hi < lo || hi - lo >= 128) error_at(c, element_node, "a bit set holds 1 to 128 values");
                else result = type_bit_set(types, element, backing, (u64)lo, (u64)(hi - lo + 1));
            }
        } else {
            u32 element = check_type(c, element_node);
            if (element != TYPE_INVALID && types->kinds[element] != KIND_ENUM) {
                error_with_type(c, element_node, "a bit set takes an enumeration or a range, not", element);
            } else if (element != TYPE_INVALID) {
                u32 first = types->field_firsts[element];
                Int128 lowest = types->field_counts[element] > 0 ? types->field_values[first] : int128_from_u64(0);
                Int128 highest = lowest;
                for (u32 i = 1; i < types->field_counts[element]; i++) {
                    if (int128_compare(types->field_values[first + i], lowest, true) < 0) lowest = types->field_values[first + i];
                    if (int128_compare(types->field_values[first + i], highest, true) > 0) highest = types->field_values[first + i];
                }
                // Odin counts the bits of an enumeration from 0 when its least member is 0 or more.
                if (!int128_is_negative(lowest)) lowest = int128_from_u64(0);
                u64 bits = int128_subtract(highest, lowest).low + 1;
                if (bits > 128) error_at(c, element_node, "a bit set holds 128 values at most");
                else result = type_bit_set(types, element, backing, lowest.low, bits);
            }
        }
        break;
    }
    case NODE_DISTINCT_TYPE: {
        u32 of = check_type(c, s->node_a[node]);
        result = type_distinct(types, of);
        break;
    }
    case NODE_STRUCT_TYPE: result = check_struct_type(c, node, named); break;
    case NODE_UNION_TYPE: result = check_union_type(c, node, named != 0 ? named : type_new(types, KIND_UNION)); break;
    case NODE_ENUM_TYPE: result = check_enum_type(c, node); break;
    case NODE_PROCEDURE_TYPE:
        c->pointer_depth++;
        result = check_procedure_type(c, node);
        c->pointer_depth--;
        break;
    case NODE_TYPEID_TYPE: result = TYPE_TYPEID; break;
    case NODE_TAGGED: {
        Text name = token_text(s, s->node_tokens[node]);
        u32 inner = s->node_a[node];
        if (text_equal(name, TEXT("simd")) && s->node_kinds[inner] == NODE_ARRAY_TYPE) {
            u32 element = check_type(c, s->node_b[inner]);
            bool ok;
            u64 count = constant_count(c, s->node_a[inner], &ok);
            if (ok && (count == 0 || (count & (count - 1)) != 0)) error_at(c, inner, "the count of lanes of a vector is a power of two");
            else if (ok) result = type_simd(types, element, count);
        } else if (text_equal(name, TEXT("soa")) && s->node_kinds[inner] == NODE_ARRAY_TYPE && s->node_a[inner] != 0) {
            u32 element = check_type(c, s->node_b[inner]);
            bool ok;
            u64 count = constant_count(c, s->node_a[inner], &ok);
            if (element != TYPE_INVALID && types->kinds[element] != KIND_STRUCT) error_with_type(c, inner, "#soa stores the fields of a record, not", element);
            else if (ok && count == 0) error_at(c, inner, "a #soa array has 1 element or more");
            else if (ok && element != TYPE_INVALID) {
                result = type_soa(types, element, count);
                if (c->pointer_depth > 0 && c->record_depth > 0) u32_array_push(c->arena, &c->deferred_arrays, result);
            }
        } else if (text_equal(name, TEXT("soa")) && s->node_kinds[inner] == NODE_SLICE_TYPE) {
            c->pointer_depth++;
            u32 element = check_type(c, s->node_a[inner]);
            c->pointer_depth--;
            if (element != TYPE_INVALID && types->kinds[element] != KIND_STRUCT) error_with_type(c, inner, "#soa stores the fields of a record, not", element);
            else if (element != TYPE_INVALID) {
                result = type_soa_slice(types, element);
                if (c->record_depth > 0) u32_array_push(c->arena, &c->deferred_arrays, result);
            }
        } else if (text_equal(name, TEXT("soa"))) {
            error_at(c, node, "#soa takes an array or a slice type: #soa[N]T or #soa[]T");
        } else if (text_equal(name, TEXT("type")) || text_equal(name, TEXT("sparse")) || text_equal(name, TEXT("partial"))) {
            // [E]T spans the least to the greatest member and a literal can
            // leave elements out, so #sparse and #partial keep the type.
            result = check_type(c, inner);
        } else {
            error_at(c, node, "this directive gives no type");
        }
        break;
    }
    default:
        error_at(c, node, "expected a type");
        break;
    }
    return result;
}

void ensure_type_resolved(Checker *c, u32 type) {
    if (c->pointer_depth != 0 || c->speculative || type == TYPE_INVALID || c->deferred_records.count == 0) return;
    Entities *e = &c->program->entities;
    for (u32 i = 0; i < c->deferred_records.count; i++) {
        u32 deferred = c->deferred_records.items[i];
        if (e->types[deferred] == type && e->states[deferred] == ENTITY_UNRESOLVED) {
            resolve_entity(c, deferred);
            return;
        }
    }
}

u32 check_type(Checker *c, u32 node) {
    Source *s = c->source;
    u32 result = TYPE_INVALID;
    Node_Kind kind = (Node_Kind)s->node_kinds[node];
    if (kind == NODE_NAME || kind == NODE_SELECTOR || kind == NODE_CALL || kind == NODE_POLYMORPHIC_TYPE) {
        Operand operand = check_expression(c, node, TYPE_INVALID);
        if (operand.mode == MODE_TYPE) result = operand.type;
        else if (operand.mode != MODE_INVALID) error_at(c, node, "expected a type, and this is a value");
    } else {
        result = check_type_expression(c, node, 0);
        Operand operand = {MODE_TYPE, result, 0};
        record(c, node, operand);
    }
    ensure_type_resolved(c, result);
    return result;
}

// A name, or module.name, of a procedure: a constant, as in Odin.
bool names_procedure(Checker *c, u32 node) {
    Program *program = c->program;
    return node_names_entity(program, node) && program->entities.kinds[program->node_entities[node]] == ENTITY_PROCEDURE;
}

// A constant, a compound literal of constants, or a name of a constant
// aggregate: the bytes of the value are known at compile time.
// A name of a variable of a file: a default value that each call reads, as in Odin.
static bool names_global_variable(Checker *c, u32 node) {
    Program *program = c->program;
    bool result = false;
    if (node_names_entity(program, node)) {
        u32 entity = program->node_entities[node];
        result = program->entities.kinds[entity] == ENTITY_VARIABLE && (program->entities.flags[entity] & ENTITY_GLOBAL) != 0;
    }
    return result;
}

bool constant_tree(Checker *c, u32 node) {
    Source *s = c->source;
    Program *program = c->program;
    bool result = false;
    if (program->node_modes[node] == MODE_CONSTANT) {
        result = true;
    } else if (s->node_kinds[node] == NODE_UNDEFINED) {
        result = true;
    } else if (s->node_kinds[node] == NODE_COMPOUND) {
        result = true;
        u32 elements = s->node_b[node];
        for (u32 i = 0; i < list_count(s, elements) && result; i++) {
            u32 item = list_items(s, elements)[i];
            u32 value = s->node_kinds[item] == NODE_FIELD_VALUE ? s->node_b[item] : item;
            if (!constant_tree(c, value)) result = false;
        }
    } else if (s->node_kinds[node] == NODE_ADDRESS) {
        u32 target = s->node_a[node];
        if (s->node_kinds[target] == NODE_COMPOUND) {
            result = constant_tree(c, target);
        } else if (names_global_variable(c, target)) {
            result = true;
        }
    } else if (s->node_kinds[node] == NODE_PROCEDURE || program->node_types[node] == TYPE_UNTYPED_NIL) {
        // A procedure literal is its address, which the image gives; nil is zero.
        result = true;
    } else if (s->node_kinds[node] == NODE_CAST && s->token_kinds[s->node_tokens[node]] == TOKEN_TRANSMUTE) {
        result = constant_tree(c, s->node_b[node]);
    } else if (s->node_kinds[node] == NODE_INDEX) {
        // An element of a constant array at a constant index: ELL[0].
        u32 base = s->node_a[node];
        u32 base_type = program->node_types[base];
        Types *types = c->types;
        bool plain = types->kinds[base_type] == KIND_ARRAY && types->bases[base_type] == 0;
        // A base with the bytes of a constant (#run) has no literal to read.
        bool literal = program->node_modes[base] != MODE_CONSTANT;
        result = plain && literal && program->node_modes[s->node_b[node]] == MODE_CONSTANT && constant_tree(c, base);
    } else if (node_names_entity(program, node)) {
        u32 entity = program->node_entities[node];
        Entity_Kind kind = (Entity_Kind)program->entities.kinds[entity];
        result = kind == ENTITY_CONSTANT || kind == ENTITY_PROCEDURE || kind == ENTITY_NIL;
    }
    return result;
}

// The value node of a constant declaration of the file, past its tags, or 0.
static u32 constant_value_node(Checker *c, u32 entity) {
    Entities *e = &c->program->entities;
    Source *s = c->source;
    u32 declaration_record = s->node_a[e->nodes[entity]];
    u32 values = record_field(s, declaration_record, 3);
    u32 index = e->value_indexes[entity];
    u32 result = 0;
    if ((record_field(s, declaration_record, 0) & DECLARATION_CONSTANT) && index < list_count(s, values)) result = list_items(s, values)[index];
    while (result != 0 && s->node_kinds[result] == NODE_TAGGED) result = s->node_a[result];
    return result;
}

// Grow :: #type proc(sheet: ^Sheet) and Sheet :: struct { grow: Grow }: the
// record resolves first, so that its field finds the procedure type unmade and
// the procedure type finds the record made. In the other order the procedure
// type would wait on itself. Gives true when the entity resolved on the way.
static bool pointed_records_resolve(Checker *c, u32 entity) {
    Entities *e = &c->program->entities;
    Source *s = c->source;
    u32 value = constant_value_node(c, entity);
    if (value != 0 && s->node_kinds[value] == NODE_PROCEDURE_TYPE) {
        u32 saved_local_count = c->local_count;
        u32 saved_local_first = c->local_first;
        u32 saved_file = c->current_file;
        c->local_first = c->local_count;
        c->current_file = file_of_node(s, e->nodes[entity]);
        u32 lists[2] = {record_field(s, s->node_a[value], 1), record_field(s, s->node_a[value], 2)};
        for (u32 l = 0; l < 2; l++) {
            for (u32 i = 0; i < list_count(s, lists[l]); i++) {
                u32 type_node = record_field(s, s->node_a[list_items(s, lists[l])[i]], 2);
                bool pointed = false;
                while (type_node != 0 && (s->node_kinds[type_node] == NODE_POINTER_TYPE || s->node_kinds[type_node] == NODE_MULTI_POINTER_TYPE ||
                                          s->node_kinds[type_node] == NODE_SLICE_TYPE)) {
                    type_node = s->node_a[type_node];
                    pointed = true;
                }
                u32 found = pointed && s->node_kinds[type_node] == NODE_NAME ? scope_lookup(c, token_text(s, s->node_tokens[type_node])) : 0;
                if (found != 0 && found - 1 != entity && e->states[found - 1] == ENTITY_UNRESOLVED && (e->flags[found - 1] & ENTITY_GLOBAL) &&
                    e->kinds[found - 1] != ENTITY_MODULE) {
                    u32 record_value = constant_value_node(c, found - 1);
                    if (record_value != 0 && (s->node_kinds[record_value] == NODE_STRUCT_TYPE || s->node_kinds[record_value] == NODE_UNION_TYPE)) {
                        resolve_entity(c, found - 1);
                    }
                }
            }
        }
        c->local_count = saved_local_count;
        c->local_first = saved_local_first;
        c->current_file = saved_file;
    }
    return e->states[entity] != ENTITY_UNRESOLVED;
}

// The value of a declaration at the level of the file, for one name.
void resolve_entity(Checker *c, u32 entity) {
    Entities *e = &c->program->entities;
    Source *s = c->source;
    if (e->states[entity] == ENTITY_RESOLVED) {
        // Nothing to do.
    } else if (c->speculative && !entity_owned(c, entity)) {
        // A declaration that another body or the file owns: one thread resolves it.
        speculation_fail();
    } else if (e->states[entity] == ENTITY_WAITING) {
        // Its unit waits on a name: the unit that reads it waits on it.
        unit_wait(c, WAIT_ENTITY, entity, (Text){NULL, 0}, 0);
    } else if (e->states[entity] == ENTITY_RESOLVING) {
        error_at(c, e->nodes[entity], "this declaration depends on itself");
        e->types[entity] = TYPE_INVALID;
        e->states[entity] = ENTITY_RESOLVED;
    } else {
        u32 declaration = e->nodes[entity];
        u32 declaration_record = s->node_a[declaration];
        u32 flags = record_field(s, declaration_record, 0);
        u32 type_node = record_field(s, declaration_record, 2);
        u32 values = record_field(s, declaration_record, 3);
        u32 index = e->value_indexes[entity];
        u32 value = index < list_count(s, values) ? list_items(s, values)[index] : 0;
        bool global = (e->flags[entity] & ENTITY_GLOBAL) != 0;
        if (global && (flags & DECLARATION_CONSTANT) && value != 0 &&
            (s->node_kinds[value] == NODE_PROCEDURE_TYPE || s->node_kinds[value] == NODE_TAGGED) &&
            pointed_records_resolve(c, entity)) {
            // The record that the procedure type points to resolved it.
            return;
        }
        // A declaration of a file is a unit of its own; a local one is a part of its body.
        Unit_Save saved = {0};
        if (global) {
            if (c->waits_enabled) unit_enter(c, UNIT_ENTITY, entity, 0, &saved);
            else c->units_checked++;
        }
        e->states[entity] = ENTITY_RESOLVING;
        // A local declaration is checked where it stands; this saves the
        // locals of the procedure that asked.
        u32 saved_local_count = c->local_count;
        u32 saved_local_first = c->local_first;
        u32 saved_first_local = c->procedure_first_local;
        u32 saved_file = c->current_file;
        if (e->flags[entity] & ENTITY_GLOBAL) {
            // The locals of the body that asked stay in place, hidden.
            c->local_first = c->local_count;
            c->procedure_first_local = c->local_count;
            c->current_file = file_of_node(s, declaration);
        }
        if (flags & DECLARATION_CONSTANT) {
            u32 inner = value;
            while (inner != 0 && s->node_kinds[inner] == NODE_TAGGED &&
                   (text_equal(token_text(s, s->node_tokens[inner]), TEXT("force_inline")) ||
                    text_equal(token_text(s, s->node_tokens[inner]), TEXT("force_no_inline")))) {
                if (text_equal(token_text(s, s->node_tokens[inner]), TEXT("force_inline"))) e->flags[entity] |= ENTITY_FORCE_INLINE;
                else e->flags[entity] |= ENTITY_FORCE_NO_INLINE;
                inner = s->node_a[inner];
            }
            Node_Kind kind = inner != 0 ? (Node_Kind)s->node_kinds[inner] : NODE_NONE;
            u32 named = kind == NODE_NAME && text_equal(e->names[entity], TEXT("_")) ? scope_lookup(c, token_text(s, s->node_tokens[inner])) : 0;
            if (value == 0) {
                error_at(c, declaration, "a constant declaration needs a value for each name");
            } else if (named != 0 && e->kinds[named - 1] == ENTITY_MODULE) {
                // _ :: name of an import: the import is used, as in Odin. It declares nothing.
                e->kinds[entity] = ENTITY_CONSTANT;
                e->types[entity] = TYPE_INVALID;
                c->program->node_entities[inner] = named - 1;
            } else if (kind == NODE_PROCEDURE && record_field(s, s->node_b[inner], 0) != 0 && signature_polymorphic(s, inner)) {
                // Each call makes an instance; the declaration has no type of its own.
                e->kinds[entity] = ENTITY_PROCEDURE;
                e->flags[entity] |= ENTITY_POLYMORPHIC;
                e->constants[entity] = inner;
                e->procedures[entity] = NO_PROCEDURE;
            } else if (kind == NODE_PROCEDURE_GROUP) {
                // Each call takes the first member that its arguments fit.
                e->kinds[entity] = ENTITY_PROCEDURE;
                e->flags[entity] |= ENTITY_GROUP;
                e->constants[entity] = inner;
                e->procedures[entity] = NO_PROCEDURE;
            } else if ((kind == NODE_STRUCT_TYPE || kind == NODE_UNION_TYPE) && record_field(s, s->node_a[inner], 1) != 0) {
                // A record with parameters: each use with arguments makes a type.
                e->kinds[entity] = ENTITY_TYPE;
                e->flags[entity] |= ENTITY_POLYMORPHIC;
                e->constants[entity] = inner;
            } else if (kind == NODE_PROCEDURE) {
                // A procedure with no body is an import: the build binds it.
                e->kinds[entity] = ENTITY_PROCEDURE;
                u32 type = check_procedure_type(c, s->node_a[inner]);
                e->types[entity] = type;
                e->procedures[entity] = procedure_register(c, inner, entity, type);
                if (record_field(s, s->node_b[inner], 0) == 0) {
                    c->program->procedure_imports[e->procedures[entity]] = 1;
                    if (!(e->flags[entity] & ENTITY_GLOBAL)) error_at(c, inner, "a procedure with no body is a declaration at the level of the file");
                }
                Operand operand = {MODE_VALUE, type, 0};
                record(c, inner, operand);
            } else if (kind == NODE_STRUCT_TYPE || kind == NODE_UNION_TYPE) {
                // The type exists before its fields, so a field can point to it.
                // A declaration that checks again after a wait keeps its type:
                // a unit that read it during the wait holds its index.
                e->kinds[entity] = ENTITY_TYPE;
                u32 type = e->types[entity] != TYPE_INVALID ? e->types[entity] : type_new(c->types, kind == NODE_STRUCT_TYPE ? KIND_STRUCT : KIND_UNION);
                c->types->names[type] = e->names[entity];
                e->types[entity] = type;
                if (c->pointer_depth > 0 && c->record_depth > 0 && !c->speculative) {
                    // Defer resolving pointed-to records until the enclosing record
                    // completes its layout, so cyclic `[N]Inner` / `^Outer` pairs
                    // never lay out an array over a 0-byte incomplete element.
                    e->states[entity] = ENTITY_UNRESOLVED;
                    u32_array_push(c->arena, &c->deferred_records, entity);
                    if (e->flags[entity] & ENTITY_GLOBAL) {
                        c->local_count = saved_local_count;
                        c->local_first = saved_local_first;
                        c->procedure_first_local = saved_first_local;
                        c->current_file = saved_file;
                    }
                    if (global && c->waits_enabled) unit_leave(c, saved);
                    return;
                }
                e->states[entity] = ENTITY_RESOLVED;
                check_type_expression(c, inner, type);
                Operand operand = {MODE_TYPE, type, 0};
                record(c, inner, operand);
            } else {
                // Alias to a named record (`Alias :: Host`): bind the alias to
                // the record's shell type before resolving the record's fields,
                // so a cyclic `^Alias` inside the record does not self-deadlock.
                if (kind == NODE_NAME && type_node == 0 && !c->speculative) {
                    u32 target_lookup = scope_lookup(c, token_text(s, s->node_tokens[inner]));
                    if (target_lookup != 0) {
                        u32 target = target_lookup - 1;
                        if (target != entity && e->states[target] == ENTITY_UNRESOLVED && (e->flags[target] & ENTITY_GLOBAL) &&
                            e->kinds[target] != ENTITY_MODULE) {
                            u32 target_val = constant_value_node(c, target);
                            Node_Kind tk = target_val != 0 ? (Node_Kind)s->node_kinds[target_val] : NODE_NONE;
                            if (tk == NODE_STRUCT_TYPE || tk == NODE_UNION_TYPE) {
                                e->kinds[target] = ENTITY_TYPE;
                                u32 t = e->types[target] != TYPE_INVALID ? e->types[target] : type_new(c->types, tk == NODE_STRUCT_TYPE ? KIND_STRUCT : KIND_UNION);
                                c->types->names[t] = e->names[target];
                                e->types[target] = t;
                                e->kinds[entity] = ENTITY_TYPE;
                                e->types[entity] = t;
                                e->states[entity] = ENTITY_RESOLVED;
                                c->program->node_entities[inner] = target;
                                record(c, inner, (Operand){MODE_TYPE, t, 0});
                                if (c->pointer_depth > 0 && c->record_depth > 0) {
                                    u32_array_push(c->arena, &c->deferred_records, target);
                                } else {
                                    resolve_entity(c, target);
                                }
                                if (e->flags[entity] & ENTITY_GLOBAL) {
                                    c->local_count = saved_local_count;
                                    c->local_first = saved_local_first;
                                    c->procedure_first_local = saved_first_local;
                                    c->current_file = saved_file;
                                }
                                if (global && c->waits_enabled) unit_leave(c, saved);
                                return;
                            }
                        }
                    }
                }
                // X: T : value gives T to its value, so {7, 7} and .Name find theirs.
                u32 declared = type_node != 0 ? check_type(c, type_node) : TYPE_INVALID;
                u32 saved_enum_type = c->current_enum_type;
                u32 saved_enum_entity = c->current_enum_entity;
                c->current_enum_type = TYPE_INVALID;
                c->current_enum_entity = s->node_kinds[value] == NODE_ENUM_TYPE ? entity + 1 : 0;
                Operand operand = check_expression(c, value, declared);
                c->current_enum_type = saved_enum_type;
                c->current_enum_entity = saved_enum_entity;
                if (operand.mode == MODE_TYPE) {
                    e->kinds[entity] = ENTITY_TYPE;
                    u32 type = operand.type;
                    // A name of a new type names it; an alias keeps the old name.
                    Node_Kind made = (Node_Kind)s->node_kinds[value];
                    if ((made == NODE_DISTINCT_TYPE || made == NODE_ENUM_TYPE) && c->types->names[type].count == 0) c->types->names[type] = e->names[entity];
                    e->types[entity] = type;
                } else if (operand.mode == MODE_CONSTANT) {
                    e->kinds[entity] = ENTITY_CONSTANT;
                    if (type_node != 0) {
                        u32 type = declared;
                        convert_to(c, value, &operand, type, "the constant");
                    }
                    e->types[entity] = operand.type;
                    e->constants[entity] = operand.constant;
                } else if (operand.mode == MODE_BUILTIN && node_names_entity(c->program, value)) {
                    // name :: intrinsics.simd_shuffle: a second name of a built-in procedure.
                    u32 target = c->program->node_entities[value];
                    e->kinds[entity] = ENTITY_BUILTIN;
                    e->procedures[entity] = e->procedures[target];
                } else if ((operand.mode == MODE_VALUE || operand.mode == MODE_PROCEDURE_GROUP) && names_procedure(c, value)) {
                    // name :: other_procedure: a second name of the procedure, as in Odin.
                    u32 target = c->program->node_entities[value];
                    e->kinds[entity] = ENTITY_PROCEDURE;
                    e->flags[entity] |= e->flags[target] & (ENTITY_POLYMORPHIC | ENTITY_GROUP);
                    e->types[entity] = e->types[target];
                    e->constants[entity] = e->constants[target];
                    e->procedures[entity] = e->procedures[target];
                } else if (operand.mode == MODE_VALUE && constant_tree(c, value)) {
                    // A constant record or array: its bytes go to the constant data.
                    e->kinds[entity] = ENTITY_CONSTANT;
                    e->types[entity] = operand.type;
                    e->constants[entity] = 0;
                } else if (operand.mode != MODE_INVALID) {
                    error_at(c, value, "the value of a constant declaration is known at compile time");
                }
            }
        } else {
            e->kinds[entity] = ENTITY_VARIABLE;
            u32 type = type_node != 0 ? check_type(c, type_node) : TYPE_INVALID;
            if (value != 0) {
                Operand operand = check_expression(c, value, type);
                if (type == TYPE_INVALID) {
                    type = variable_type_default(c, value, operand.type);
                    if (operand.type == TYPE_UNTYPED_NIL) error_at(c, value, "nil has no type: give the variable a type");
                }
                convert_to(c, value, &operand, type, "the variable");
                if (operand.mode != MODE_INVALID && (e->flags[entity] & ENTITY_GLOBAL) && !constant_tree(c, value)) {
                    error_at(c, value, "a variable at the level of the file starts with a constant value");
                }
            }
            e->types[entity] = type;
        }
        if (e->flags[entity] & ENTITY_GLOBAL) {
            c->local_count = saved_local_count;
            c->local_first = saved_local_first;
            c->procedure_first_local = saved_first_local;
            c->current_file = saved_file;
        }
        e->states[entity] = ENTITY_RESOLVED;
        if (global && c->waits_enabled) unit_leave(c, saved);
    }
}


// Inserts a declaration in the scope of its source module. The table grows
// at half full, because generated code adds declarations during the check.
// A declaration @(private="file") in the table of its file.
static bool file_insert(Checker *c, u32 file, u32 entity) {
    if (c->file_slots[file] == NULL) {
        c->file_capacities[file] = 16;
        c->file_slots[file] = ARENA_PUSH_ARRAY(c->arena, u32, 16);
    }
    if ((c->file_counts[file] + 1) * 2 > c->file_capacities[file]) {
        u32 capacity = c->file_capacities[file] * 2;
        u32 *slots = ARENA_PUSH_ARRAY(c->arena, u32, capacity);
        for (u32 i = 0; i < c->file_capacities[file]; i++) {
            if (c->file_slots[file][i] != 0) table_insert(c, slots, capacity, c->file_slots[file][i] - 1);
        }
        c->file_slots[file] = slots;
        c->file_capacities[file] = capacity;
    }
    Text name = c->program->entities.names[entity];
    u32 hash = text_hash(name);
    bool result = table_insert_hashed(c, c->file_slots[file], c->file_capacities[file], entity, hash);
    if (result) {
        c->file_counts[file]++;
        if (!c->file_shadows_universe[file] && table_find_hashed(c, c->universe_slots, c->universe_capacity, name, hash) != 0) c->file_shadows_universe[file] = 1;
    }
    return result;
}

static bool module_insert(Checker *c, u32 module, u32 entity) {
    if ((c->module_counts[module] + 1) * 2 > c->module_capacities[module]) {
        u32 capacity = c->module_capacities[module] * 2;
        u32 *slots = ARENA_PUSH_ARRAY(c->arena, u32, capacity);
        for (u32 i = 0; i < c->module_capacities[module]; i++) {
            if (c->module_slots[module][i] != 0) table_insert(c, slots, capacity, c->module_slots[module][i] - 1);
        }
        c->module_slots[module] = slots;
        c->module_capacities[module] = capacity;
    }
    Text name = c->program->entities.names[entity];
    u32 hash = text_hash(name);
    bool result = table_insert_hashed(c, c->module_slots[module], c->module_capacities[module], entity, hash);
    if (result) {
        c->module_counts[module]++;
        if (!c->module_shadows_universe[module] && table_find_hashed(c, c->universe_slots, c->universe_capacity, name, hash) != 0) c->module_shadows_universe[module] = 1;
    }
    return result;
}

// Generated code sees the imports of the file of its insert.
void generated_imports(Checker *c, u32 generated, u32 origin) {
    c->file_import_firsts[generated] = c->file_import_firsts[origin];
    c->file_import_counts[generated] = c->file_import_counts[origin];
}

static bool is_insert(Source *s, u32 node) {
    u32 inner = s->node_kinds[node] == NODE_EXPRESSION_STATEMENT ? s->node_a[node] : 0;
    return inner != 0 && s->node_kinds[inner] == NODE_TAGGED && text_equal(token_text(s, s->node_tokens[inner]), TEXT("insert"));
}

bool insert_source(Checker *c, u32 tagged, Text *text, u32 *block) {
    Source *s = c->source;
    Operand value = check_expression(c, s->node_a[tagged], TYPE_INVALID);
    u32 code = prelude_type(c, TEXT("Code"));
    bool is_code = value.mode == MODE_CONSTANT && value.type == code && code != TYPE_INVALID;
    bool is_text = value.mode == MODE_CONSTANT && c->program->constants.kinds[value.constant] == CONSTANT_STRING;
    *block = is_code ? (u32)c->program->constants.integers[value.constant].low : 0;
    if (is_text) *text = c->program->constants.strings[value.constant];
    if (!is_code && !is_text && value.mode != MODE_INVALID) error_at(c, tagged, "#insert takes a constant string or a Code");
    return is_code || is_text;
}

static void collect_list(Checker *c, u32 file, u32 list);

// The lists of declarations at the level of the files: the root of each file,
// then the branch of each when that holds, and the declarations of each
// insert, in the order in which they come. Each list is collected, then its
// whens and inserts add the lists after it.
static void file_lists_push(Checker *c, u32 file, u32 list) {
    u32_array_push(c->arena, &c->file_lists, file);
    u32_array_push(c->arena, &c->file_lists, list);
}

static void file_level_expand(Checker *c, u32 file, u32 list) {
    if (!c->has_file_expansions) return;
    Source *s = c->source;
    Constants *k = &c->program->constants;
    c->current_file = file;
    for (u32 i = 0; i < list_count(s, list); i++) {
        u32 node = list_items(s, list)[i];
        Text text;
        u32 block;
        if (s->node_kinds[node] == NODE_IF) {
            // when: the branch that holds joins the source module. A chain
            // of else when goes down its branches.
            u32 at = node;
            u32 chosen = 0;
            bool done = false;
            while (!done) {
                u32 fields = s->node_a[at];
                Operand condition = check_value_of_type(c, record_field(s, fields, 1), TYPE_BOOL, "the condition has the type");
                u32 else_body = record_field(s, fields, 3);
                done = true;
                if (condition.mode != MODE_CONSTANT) {
                    if (condition.mode != MODE_INVALID) error_at(c, record_field(s, fields, 1), "the condition of #if is a constant");
                } else if (k->integers[condition.constant].low != 0) {
                    chosen = record_field(s, fields, 2);
                } else if (else_body != 0 && s->node_kinds[else_body] == NODE_IF) {
                    at = else_body;
                    done = false;
                } else {
                    chosen = else_body;
                }
            }
            if (chosen != 0) {
                collect_list(c, file, s->node_a[chosen]);
                file_lists_push(c, file, s->node_a[chosen]);
            }
        } else if (is_insert(s, node) && insert_source(c, s->node_a[node], &text, &block)) {
            if (block != 0) {
                // A Code: its declarations, parsed again, in this file.
                u32 parsed = parse_block_again(c->arena, s, block, false);
                if (parsed != 0) {
                    collect_list(c, file, s->node_a[parsed]);
                    file_lists_push(c, file, s->node_a[parsed]);
                }
            } else {
                u32 generated = source_add_generated(c->arena, s, s->token_starts[s->node_tokens[s->node_a[node]]], text, s->file_modules[file], false);
                if (generated != FILE_MOST) {
                    generated_imports(c, generated, file);
                    collect_list(c, generated, s->node_a[s->file_roots[generated]]);
                    file_lists_push(c, generated, s->node_a[s->file_roots[generated]]);
                }
            }
        }
        c->current_file = file;
    }
}

// The files from the first one: the first check, or the texts that a round adds.
static void file_level(Checker *c, u32 first) {
    Source *s = c->source;
    u32 initial = s->file_count;
    u32 first_list = c->file_lists.count;
    for (u32 file = first; file < initial; file++) {
        c->file_import_firsts[file] = c->imports.count;
        collect_list(c, file, s->node_a[s->file_roots[file]]);
        c->file_import_counts[file] = c->imports.count - c->file_import_firsts[file];
        file_lists_push(c, file, s->node_a[s->file_roots[file]]);
    }
    for (u32 i = first_list; i < c->file_lists.count; i += 2) file_level_expand(c, c->file_lists.items[i], c->file_lists.items[i + 1]);
}

// The scopes of the source modules from the first one that has none, sized
// from their declarations.
static void module_scopes_create(Checker *c) {
    Source *s = c->source;
    u32 first = c->module_scope_count;
    for (u32 file = 0; file < s->file_count; file++) {
        if (s->file_modules[file] >= first) c->module_capacities[s->file_modules[file]] += list_count(s, s->node_a[s->file_roots[file]]) * 2 + 16;
    }
    for (u32 module = first; module < s->module_count; module++) {
        u32 capacity = 64;
        while (capacity < c->module_capacities[module]) capacity *= 2;
        c->module_capacities[module] = capacity;
        c->module_slots[module] = ARENA_PUSH_ARRAY(c->arena, u32, capacity);
    }
    c->module_scope_count = s->module_count;
}

// The flags of the attributes that the compiler acts on. The others stay on
// the declaration, for the build program.
static u32 declaration_flags(Checker *c, u32 declaration) {
    Source *s = c->source;
    u32 result = 0;
    if (record_field(s, s->node_a[declaration], 4) == 0) return result;
    u32 private_attribute = declaration_attribute(s, declaration, TEXT("private"));
    if (private_attribute != 0) {
        bool file = s->node_kinds[private_attribute] == NODE_FIELD_VALUE;
        if (file) {
            u32 value = s->node_b[private_attribute];
            Text text = token_text(s, s->node_tokens[value]);
            if (!text_equal(text, TEXT("\"file\"")) && !text_equal(text, TEXT("\"package\""))) error_at(c, value, "@(private) takes \"file\" or \"package\"");
            file = text_equal(text, TEXT("\"file\""));
        }
        result |= file ? ENTITY_FILE_PRIVATE : ENTITY_PRIVATE;
    }
    if (declaration_attribute(s, declaration, TEXT("export")) != 0) result |= ENTITY_EXPORT;
    if (declaration_attribute(s, declaration, TEXT("require_results")) != 0) result |= ENTITY_REQUIRE_RESULTS;
    if (declaration_attribute(s, declaration, TEXT("rodata")) != 0) result |= ENTITY_RODATA;
    return result;
}

static void collect_list(Checker *c, u32 file, u32 declarations) {
    Source *s = c->source;
    u32 module = s->file_modules[file];
    bool root = declarations == s->node_a[s->file_roots[file]] && file < FILE_MOST && !s->file_statements[file];
    for (u32 i = 0; i < list_count(s, declarations); i++) {
        u32 node = list_items(s, declarations)[i];
        Node_Kind kind = (Node_Kind)s->node_kinds[node];
        if (kind == NODE_DECLARATION) {
            u32 declaration_record = s->node_a[node];
            u32 flags = record_field(s, declaration_record, 0);
            u32 names = record_field(s, declaration_record, 1);
            u32 values = record_field(s, declaration_record, 3);
            if ((flags & DECLARATION_CONSTANT) && list_count(s, values) != list_count(s, names)) {
                error_at(c, node, "a constant declaration needs a value for each name");
            }
            if (!(flags & DECLARATION_CONSTANT) && list_count(s, values) > 1 && list_count(s, values) != list_count(s, names)) {
                error_at(c, node, "the count of values is not the count of names");
            }
            u32 attribute_flags = declaration_flags(c, node);
            for (u32 n = 0; n < list_count(s, names); n++) {
                u32 name_node = list_items(s, names)[n];
                u32 entity = entity_add(c, (flags & DECLARATION_CONSTANT) ? ENTITY_CONSTANT : ENTITY_VARIABLE, token_text(s, s->node_tokens[name_node]), node);
                c->program->entities.value_indexes[entity] = n;
                c->program->entities.flags[entity] |= ENTITY_GLOBAL | attribute_flags;
                if (!(flags & DECLARATION_CONSTANT)) u32_array_push(c->arena, &c->program->global_variables, entity);
                c->program->node_entities[name_node] = entity;
                if (attribute_flags & ENTITY_FILE_PRIVATE) {
                    if (!file_insert(c, file, entity)) error_at(c, name_node, "a declaration of this file has this name already");
                } else if (!module_insert(c, module, entity)) {
                    error_at(c, name_node, "a declaration of this source module has this name already");
                }
            }
        } else if (kind == NODE_IMPORT && (s->node_b[node] == 0 || !root)) {
            error_at(c, node, "an import comes at the level of a file of the source, outside when and generated code");
        } else if (kind == NODE_IMPORT) {
            // The name of the import: its own, or the last part of its path.
            u32 target = s->node_b[node] - 1;
            Text name;
            if (s->node_a[node] != 0) {
                name = token_text(s, s->node_a[node] - 1);
            } else {
                Text quoted = token_text(s, s->node_tokens[node]);
                Text path = {quoted.bytes + 1, quoted.count - 2};
                u64 start = 0;
                for (u64 i = 0; i < path.count; i++) {
                    if (path.bytes[i] == '/' || path.bytes[i] == ':') start = i + 1;
                }
                name = (Text){path.bytes + start, path.count - start};
            }
            u32 entity = entity_add(c, ENTITY_MODULE, name, node);
            c->program->entities.states[entity] = ENTITY_RESOLVED;
            c->program->entities.procedures[entity] = target;
            c->program->node_entities[node] = entity;
            u32_array_push(c->arena, &c->imports, entity);
        } else if (kind == NODE_IF) {
            // A when: its branch is collected once the declarations of all files are.
            c->has_file_expansions = true;
        } else if (kind == NODE_EXPRESSION_STATEMENT) {
            c->has_file_expressions = true;
            if (is_insert(s, node)) c->has_file_expansions = true;
        }
    }
}

// The speculative check of bodies (src/md/infrastructure/compiler_architecture.md,
// "The parallel check of bodies"). Each body that no check started gets
// ranges of entities and constants from its count of nodes, and checks on a
// thread with the shared state frozen: a new type, a new procedure, an
// instance, a run, a diagnostic or a flag of a declaration it does not own
// fails it. A failed body leaves nothing: its ranges and its marks are
// cleared, and the loop on one thread checks it again. A body that passes
// read only what existed before the jobs, and the types are made only on one
// thread in the order of the procedures, so the output does not depend on the
// threads.
// The ranges are tight: a body that passes its range fails and checks on one
// thread. Wide ranges cost pages: the writes spread over them.
#define SPECULATION_NODES_PER_ENTITY 4
#define SPECULATION_NODES_PER_CONSTANT 2

typedef struct Speculation {
    Checker *main;
    Checker *workers[64];
    U32_Array calls[64];       // the context calls of each worker
    u32 *procedures;           // the bodies of the batch
    u32 *entity_starts;
    u32 *entity_limits;
    u32 *entity_ends;
    u32 *constant_starts;
    u32 *constant_limits;
    u32 *constant_ends;
    u32 *call_workers;
    u32 *call_firsts;
    u32 *call_ends;
    bool *failed;
    // The pending types of each worker, and of each body: their range.
    Types_Pending pending[64];
    u32 *type_firsts;
    u32 *type_ends;
} Speculation;

// The nodes of a procedure: from the first node of its literal to its own.
static u32 procedure_first_node(Checker *c, u32 procedure) {
    Source *s = c->source;
    u32 node = c->program->procedure_nodes[procedure];
    return record_field(s, s->node_b[node], 3);
}

static void speculation_job(void *argument, u32 worker, u32 index) {
    Speculation *work = (Speculation *)argument;
    Checker *main = work->main;
    Checker *c = work->workers[worker];
    if (c == NULL) {
        // The checker of the worker: a copy of the main one, with its own
        // locals, its own arena and no diagnostics.
        Source *s = main->source;
        Arena *arena = &s->check_arenas[worker];
        c = ARENA_PUSH_ARRAY(arena, Checker, 1);
        memcpy(c, main, sizeof(Checker));
        c->arena = arena;
        c->locals = ARENA_PUSH_ARRAY(arena, u32, LOCAL_CAPACITY);
        c->local_capacity = LOCAL_CAPACITY;
        c->diagnostics = ARENA_PUSH_ARRAY(arena, Output, 1);
        c->diagnostics->stream = -1;
        c->speculative = true;
        c->context_calls = &work->calls[worker];
        work->workers[worker] = c;
    }
    Program *program = main->program;
    u32 procedure = work->procedures[index];
    c->local_count = 0;
    c->procedure = NO_PROCEDURE;
    c->job_procedure = procedure;
    c->entity_first = work->entity_starts[index];
    c->entity_next = work->entity_starts[index];
    c->entity_limit = work->entity_limits[index];
    c->constant_next = work->constant_starts[index];
    c->constant_limit = work->constant_limits[index];
    c->diagnostics->count = 0;
    u32 call_first = work->calls[worker].count;
    Types_Pending *pending = &work->pending[worker];
    types_pending_select(pending);
    types_pending_unit(pending);
    u32 type_first = pending->type_next;
    u32 field_first = pending->field_next;
    speculation_reset();
    check_procedure_body(c, procedure);
    bool failed = speculation_failed();
    if (failed) {
        // Its pending types and fields give their room back.
        pending->type_next = type_first;
        pending->field_next = field_first;
    }
    work->type_firsts[index] = type_first;
    work->type_ends[index] = pending->type_next;
    work->failed[index] = failed;
    work->entity_ends[index] = c->entity_next;
    work->constant_ends[index] = c->constant_next;
    work->call_workers[index] = worker;
    work->call_firsts[index] = call_first;
    work->call_ends[index] = work->calls[worker].count;
    if (failed) {
        // Nothing of the body stays: the loop on one thread checks it again.
        Entities *e = &program->entities;
        for (u32 entity = work->entity_starts[index]; entity < c->entity_next; entity++) {
            e->kinds[entity] = ENTITY_NONE;
            e->flags[entity] = 0;
            e->states[entity] = ENTITY_UNRESOLVED;
        }
        for (u32 constant = work->constant_starts[index]; constant < c->constant_next; constant++) program->constants.kinds[constant] = 0;
        u32 first = procedure_first_node(main, procedure);
        u32 last = program->procedure_nodes[procedure];
        for (u32 node = first; node <= last; node++) main->node_broken[node] = 0;
        main->procedure_done[procedure] = 0;
        main->procedure_complete[procedure] = 0;
        program->procedure_context_uses[procedure] = 0;
        program->procedure_context_pushes[procedure] = 0;
        work->calls[worker].count = call_first;
        work->call_ends[index] = call_first;
    }
}

// The indices of the pending types of a body, rewritten to their final ones:
// the types and conversions of its nodes, the types of its entities, and
// the values of its constants of typeid, once each.
static u32 pending_final(u32 type, const u32 *map, u32 base, u32 end) {
    return type >= base && type < end ? map[type - base] : type;
}

static void pending_typeid(Checker *c, Speculation *work, u32 constant, const u32 *map, u32 base, u32 end, u8 *rewritten) {
    Constants *k = &c->program->constants;
    u32 first = work->constant_starts[0];
    if (constant >= first && constant - first < k->count - first && !rewritten[constant - first]) {
        rewritten[constant - first] = 1;
        u64 value = k->integers[constant].low;
        if (value > 0) k->integers[constant] = int128_from_u64((u64)pending_final((u32)(value - 1), map, base, end) + 1);
    }
}

static void pending_rewrite(Checker *c, Speculation *work, u32 index, const u32 *map, u32 base, u32 end, u8 *rewritten) {
    Program *program = c->program;
    u32 procedure = work->procedures[index];
    u32 first = procedure_first_node(c, procedure);
    u32 last = program->procedure_nodes[procedure];
    for (u32 node = first; node <= last; node++) {
        program->node_types[node] = pending_final(program->node_types[node], map, base, end);
        program->node_conversions[node] = pending_final(program->node_conversions[node], map, base, end);
        if (program->node_types[node] == TYPE_TYPEID && program->node_modes[node] == MODE_CONSTANT) pending_typeid(c, work, program->node_constants[node], map, base, end, rewritten);
    }
    Entities *e = &program->entities;
    for (u32 entity = work->entity_starts[index]; entity < work->entity_ends[index]; entity++) {
        e->types[entity] = pending_final(e->types[entity], map, base, end);
        if (e->types[entity] == TYPE_TYPEID && e->kinds[entity] == ENTITY_CONSTANT) pending_typeid(c, work, e->constants[entity], map, base, end, rewritten);
    }
}

static void bodies_speculate(Checker *c) {
    Program *program = c->program;
    Source *s = c->source;
    Entities *e = &program->entities;
    Constants *k = &program->constants;
    u32 total = program->procedure_count;
    Speculation *work = ARENA_PUSH_ARRAY(c->arena, Speculation, 1);
    work->main = c;
    work->procedures = ARENA_PUSH_ARRAY_UNINITIALIZED(c->arena, u32, total + 1);
    u32 count = 0;
    for (u32 p = 0; p < total; p++) {
        bool literal = s->node_kinds[program->procedure_nodes[p]] == NODE_PROCEDURE;
        u32 body = literal ? record_field(s, s->node_b[program->procedure_nodes[p]], 0) : 0;
        bool is_asm = body != 0 && s->node_kinds[body] == NODE_ASM_BODY;
        // A body whose declaration waits waits with it, on one thread.
        u32 entity = program->procedure_entities[p];
        bool waits = entity != 0 && e->states[entity] == ENTITY_WAITING;
        if (!c->procedure_done[p] && !program->procedure_imports[p] && !is_asm && program->procedure_snapshots[p] == NULL && literal && !waits) work->procedures[count++] = p;
    }
    work->entity_starts = ARENA_PUSH_ARRAY_UNINITIALIZED(c->arena, u32, count + 1);
    work->entity_limits = ARENA_PUSH_ARRAY_UNINITIALIZED(c->arena, u32, count + 1);
    work->entity_ends = ARENA_PUSH_ARRAY_UNINITIALIZED(c->arena, u32, count + 1);
    work->constant_starts = ARENA_PUSH_ARRAY_UNINITIALIZED(c->arena, u32, count + 1);
    work->constant_limits = ARENA_PUSH_ARRAY_UNINITIALIZED(c->arena, u32, count + 1);
    work->constant_ends = ARENA_PUSH_ARRAY_UNINITIALIZED(c->arena, u32, count + 1);
    work->call_workers = ARENA_PUSH_ARRAY_UNINITIALIZED(c->arena, u32, count + 1);
    work->call_firsts = ARENA_PUSH_ARRAY_UNINITIALIZED(c->arena, u32, count + 1);
    work->call_ends = ARENA_PUSH_ARRAY_UNINITIALIZED(c->arena, u32, count + 1);
    work->failed = ARENA_PUSH_ARRAY_UNINITIALIZED(c->arena, bool, count + 1);
    work->type_firsts = ARENA_PUSH_ARRAY_UNINITIALIZED(c->arena, u32, count + 1);
    work->type_ends = ARENA_PUSH_ARRAY_UNINITIALIZED(c->arena, u32, count + 1);
    // The ranges, in the order of the procedures, from the ends of the arrays.
    u64 entity_at = e->count;
    u64 constant_at = k->count;
    for (u32 i = 0; i < count; i++) {
        u32 p = work->procedures[i];
        u32 nodes = program->procedure_nodes[p] - procedure_first_node(c, p) + 1;
        work->entity_starts[i] = (u32)entity_at;
        entity_at += (u64)nodes / SPECULATION_NODES_PER_ENTITY + 4;
        work->entity_limits[i] = (u32)entity_at;
        work->constant_starts[i] = (u32)constant_at;
        constant_at += (u64)nodes / SPECULATION_NODES_PER_CONSTANT + 2;
        work->constant_limits[i] = (u32)constant_at;
    }
    bool room = entity_at < e->capacity - 1 && constant_at < k->capacity - 1;
    if (count > 0 && room) {
        const Compile_Options *options = s->options;
        u32 threads = jobs_thread_count(options != NULL ? options->threads : 1);
        for (u32 t = s->check_arena_count; t < threads; t++) {
            if (!arena_create(&s->check_arenas[t], (u64)1 << 32)) fault_stop(__FILE__, __LINE__, "the system refused the arena of a thread of the check");
            s->check_arena_count = t + 1;
        }
        // The pending types: the upper half of the free types and fields,
        // a range for each worker; the joins below leave nothing there.
        Types *types = c->types;
        u32 free_types = types->capacity - 1 - types->count;
        u32 region_base = types->count + free_types / 2;
        u32 type_share = (free_types - free_types / 2) / threads;
        u32 free_fields = types->field_capacity - 1024 - types->field_count;
        u32 field_base = types->field_count + free_fields / 2;
        u32 field_share = (free_fields - free_fields / 2) / threads;
        for (u32 t = 0; t < threads; t++) {
            Types_Pending *p = &work->pending[t];
            p->type_next = region_base + t * type_share;
            p->type_limit = p->type_next + type_share;
            p->field_next = field_base + t * field_share;
            p->field_limit = p->field_next + field_share;
            p->capacity = 4096;
            p->slots = ARENA_PUSH_ARRAY(c->arena, u32, p->capacity);
            p->used = ARENA_PUSH_ARRAY_UNINITIALIZED(c->arena, u32, p->capacity);
        }
        u32 region_end = region_base + type_share * threads;
        types->frozen = true;
        jobs_run(c->arena, threads, options != NULL ? options->schedule_seed : 0, count, speculation_job, work);
        types->frozen = false;
        types_pending_select(NULL);
        e->count = (u32)entity_at;
        k->count = (u32)constant_at;
        // Join pending types and context calls in one pass in procedure order.
        u32 *map = NULL;
        u8 *rewritten = NULL;
        for (u32 i = 0; i < count; i++) {
            if (work->failed[i]) continue;
            c->units_checked++;
            if (work->type_ends[i] != work->type_firsts[i]) {
                if (map == NULL) {
                    map = ARENA_PUSH_ARRAY_UNINITIALIZED(c->arena, u32, region_end - region_base + 1);
                    rewritten = ARENA_PUSH_ARRAY(c->arena, u8, (u32)(constant_at - work->constant_starts[0]) + 1);
                }
                types_pending_join(types, work->type_firsts[i], work->type_ends[i], map, region_base, region_end);
                pending_rewrite(c, work, i, map, region_base, region_end, rewritten);
            }
            if (work->call_firsts[i] != work->call_ends[i]) {
                U32_Array *calls = &work->calls[work->call_workers[i]];
                for (u32 j = work->call_firsts[i]; j < work->call_ends[i]; j++) u32_array_push(c->arena, &program->context_calls, calls->items[j]);
            }
        }
    }
}

// The units that no check has done, in the order of the first check: the
// declarations of the files, then the directive statements of the lists from
// c->file_list_done and the statements that wake, then the bodies.
static void units_check(Checker *c, bool speculate) {
    Program *program = c->program;
    Source *s = c->source;
    Entities *e = &program->entities;
    // Each declaration of the file, in the order of the source; each one
    // resolves the ones it reads first.
    for (u32 entity = 0; entity < e->count; entity++) {
        if ((e->flags[entity] & ENTITY_GLOBAL) && e->states[entity] == ENTITY_UNRESOLVED) resolve_entity(c, entity);
    }
    // The directive statements, as #assert: the ones that waited, then the
    // ones of the new lists.
    for (u32 i = 0; i + 1 < c->statement_rechecks.count; i += 2) check_statement_unit(c, c->statement_rechecks.items[i], c->statement_rechecks.items[i + 1]);
    c->statement_rechecks.count = 0;
    for (u32 at = c->file_list_done; c->has_file_expressions && at < c->file_lists.count; at += 2) {
        u32 file = c->file_lists.items[at];
        u32 declarations = c->file_lists.items[at + 1];
        for (u32 i = 0; i < list_count(s, declarations); i++) {
            u32 node = list_items(s, declarations)[i];
            bool added = s->node_kinds[node] == NODE_EXPRESSION_STATEMENT && s->node_kinds[s->node_a[node]] == NODE_TAGGED &&
                         text_equal(token_text(s, s->node_tokens[s->node_a[node]]), TEXT("add_context"));
            if (s->node_kinds[node] == NODE_EXPRESSION_STATEMENT && !added && !is_insert(s, node)) check_statement_unit(c, node, file);
        }
    }
    c->file_list_done = c->file_lists.count;
    // The bodies, after every declaration of the file has its type: first a
    // speculative check of each on the threads, then the ones that it could
    // not finish on this thread, in their order. A body can register nested
    // procedures, which this loop reaches too.
    if (speculate) bodies_speculate(c);
    for (u32 p = 0; p < program->procedure_count; p++) {
        if (!c->procedure_done[p]) check_body_unit(c, p);
    }
}

void check_continue(Checker *c, const Text *texts, u32 count) {
    Source *s = c->source;
    c->units_checked = 0;
    u32 first_file = s->file_count;
    bool ok = true;
    for (u32 i = 0; i < count && ok; i++) ok = source_add_root_text(c->arena, s, texts[i]) != FILE_MOST;
    if (ok) {
        // The new modules that the imports of the texts load, then the
        // declarations of the texts in the scopes.
        u32 first_module = c->module_scope_count;
        module_scopes_create(c);
        intrinsics_create(c, first_module);
        file_level(c, first_file);
        c->rechecking = true;
        units_wake(c, false);
        units_check(c, false);
        c->rechecking = false;
    }
}

void check_fail_waits(Checker *c) {
    // No round declares their names: with no waits, the units give their diagnostics.
    c->waits_enabled = false;
    c->rechecking = true;
    units_wake(c, true);
    units_check(c, false);
    c->rechecking = false;
}

bool check_end(Checker *c) {
    context_close(c);
    interpreter_destroy(c);
    bool result = c->source->error_count == 0;
    return result;
}

bool check(Arena *arena, Program *program) {
    bool result = check_end(check_begin(arena, program, false));
    return result;
}

Checker *check_begin(Arena *arena, Program *program, bool waits) {
    Checker *c = ARENA_PUSH_ARRAY(arena, Checker, 1);
    c->arena = arena;
    c->waits_enabled = waits;
    c->program = program;
    c->source = &program->source;
    c->types = &program->types;
    Source *s = c->source;

    // The bounds come from the count of nodes: a node declares one entity,
    // makes a few constants and holds one procedure at most.
    // Generated code adds nodes during the check: it has as many as the
    // source again, and 65536 more. The parser stops at that bound.
    u32 room = s->node_count * 2 + (1u << 16);
    if (room > s->node_capacity) room = s->node_capacity;
    s->node_capacity = room;
    u32 ENTITY_CAPACITY = room + 256;
    u32 CONSTANT_CAPACITY = room * 4 + 256;
    u32 PROCEDURE_CAPACITY = room + 16;
    types_create(&program->types, arena, room);
    program->types.target_windows = text_equal(target_system(&program->source), TEXT("Windows"));
    Entities *e = &program->entities;
    e->capacity = ENTITY_CAPACITY;
    e->kinds = ARENA_PUSH_ARRAY(arena, u8, ENTITY_CAPACITY);
    e->states = ARENA_PUSH_ARRAY(arena, u8, ENTITY_CAPACITY);
    e->names = ARENA_PUSH_ARRAY(arena, Text, ENTITY_CAPACITY);
    e->nodes = ARENA_PUSH_ARRAY(arena, u32, ENTITY_CAPACITY);
    e->value_indexes = ARENA_PUSH_ARRAY(arena, u32, ENTITY_CAPACITY);
    e->types = ARENA_PUSH_ARRAY(arena, u32, ENTITY_CAPACITY);
    e->constants = ARENA_PUSH_ARRAY(arena, u32, ENTITY_CAPACITY);
    e->flags = ARENA_PUSH_ARRAY(arena, u32, ENTITY_CAPACITY);
    e->procedures = ARENA_PUSH_ARRAY(arena, u32, ENTITY_CAPACITY);
    // The entity 0 has no name: it marks the start of a block in the local scopes.
    entity_add(c, ENTITY_NONE, (Text){NULL, 0}, 0);
    Constants *k = &program->constants;
    k->capacity = CONSTANT_CAPACITY;
    k->kinds = ARENA_PUSH_ARRAY(arena, u8, CONSTANT_CAPACITY);
    k->integers = ARENA_PUSH_ARRAY(arena, Int128, CONSTANT_CAPACITY);
    k->floats = ARENA_PUSH_ARRAY(arena, double, CONSTANT_CAPACITY);
    k->strings = ARENA_PUSH_ARRAY(arena, Text, CONSTANT_CAPACITY);
    // The constant 0 is "no constant".
    k->count = 1;
    program->node_types = ARENA_PUSH_ARRAY(arena, u32, room);
    program->node_modes = ARENA_PUSH_ARRAY(arena, u8, room);
    program->node_constants = ARENA_PUSH_ARRAY(arena, u32, room);
    program->node_entities = ARENA_PUSH_ARRAY(arena, u32, room);
    program->node_conversions = ARENA_PUSH_ARRAY(arena, u32, room);
    program->procedure_capacity = PROCEDURE_CAPACITY;
    program->procedure_nodes = ARENA_PUSH_ARRAY(arena, u32, PROCEDURE_CAPACITY);
    program->procedure_entities = ARENA_PUSH_ARRAY(arena, u32, PROCEDURE_CAPACITY);
    program->procedure_types = ARENA_PUSH_ARRAY(arena, u32, PROCEDURE_CAPACITY);
    program->procedure_entity_firsts = ARENA_PUSH_ARRAY(arena, u32, PROCEDURE_CAPACITY);
    program->procedure_entity_ends = ARENA_PUSH_ARRAY(arena, u32, PROCEDURE_CAPACITY);
    program->procedure_snapshots = ARENA_PUSH_ARRAY(arena, Snapshot *, PROCEDURE_CAPACITY);
    program->procedure_imports = ARENA_PUSH_ARRAY(arena, u8, PROCEDURE_CAPACITY);
    program->procedure_asms = ARENA_PUSH_ARRAY(arena, void *, PROCEDURE_CAPACITY);
    program->procedure_context_uses = ARENA_PUSH_ARRAY(arena, u32, PROCEDURE_CAPACITY);
    program->procedure_context_pushes = ARENA_PUSH_ARRAY(arena, u8, PROCEDURE_CAPACITY);

    // The scope of each source module, sized from its declarations. A later
    // round can load more modules.
    c->module_slots = ARENA_PUSH_ARRAY(arena, u32 *, MODULE_MOST);
    c->module_capacities = ARENA_PUSH_ARRAY(arena, u32, MODULE_MOST);
    c->file_import_firsts = ARENA_PUSH_ARRAY(arena, u32, FILE_MOST);
    c->file_import_counts = ARENA_PUSH_ARRAY(arena, u32, FILE_MOST);
    c->file_slots = ARENA_PUSH_ARRAY(arena, u32 *, FILE_MOST);
    c->file_capacities = ARENA_PUSH_ARRAY(arena, u32, FILE_MOST);
    c->file_counts = ARENA_PUSH_ARRAY(arena, u32, FILE_MOST);
    c->module_counts = ARENA_PUSH_ARRAY(arena, u32, MODULE_MOST);
    c->module_shadows_universe = ARENA_PUSH_ARRAY(arena, u8, MODULE_MOST);
    c->file_shadows_universe = ARENA_PUSH_ARRAY(arena, u8, FILE_MOST);
    module_scopes_create(c);
    c->universe_capacity = 128;
    c->universe_slots = ARENA_PUSH_ARRAY(arena, u32, c->universe_capacity);
    c->local_capacity = LOCAL_CAPACITY;
    c->locals = ARENA_PUSH_ARRAY(arena, u32, LOCAL_CAPACITY);
    c->procedure = NO_PROCEDURE;
    c->diagnostics = s->diagnostics;
    c->procedure_done = ARENA_PUSH_ARRAY(arena, u8, PROCEDURE_CAPACITY);
    c->procedure_complete = ARENA_PUSH_ARRAY(arena, u8, PROCEDURE_CAPACITY);
    c->procedure_waiting = ARENA_PUSH_ARRAY(arena, u8, PROCEDURE_CAPACITY);
    c->node_broken = ARENA_PUSH_ARRAY(arena, u8, room);

    data_create(arena, program);
    universe_create(c);
    intrinsics_create(c, 0);
    file_level(c, 0);
    context_create(c);
    // bounds_failed has its procedure before any #run lowers a bounds check.
    program->bounds_failed_procedure = NO_PROCEDURE;
    u32 bounds = s->prelude_module != 0 ? module_lookup(c, s->prelude_module, TEXT("bounds_failed")) : 0;
    if (bounds != 0) {
        resolve_entity(c, bounds - 1);
        program->bounds_failed_procedure = e->procedures[bounds - 1];
    }
    // Tag prelude big-endian integer types so typed read/write byte-swaps them.
    if (s->prelude_module != 0) {
        static const char *const be_names[] = {"u16be", "u32be", "u64be", "i16be", "i32be", "i64be"};
        for (u32 i = 0; i < COUNT_OF(be_names); i++) {
            u32 ent = module_lookup(c, s->prelude_module, text_of_c(be_names[i]));
            if (ent != 0) {
                resolve_entity(c, ent - 1);
                c->types->flags[e->types[ent - 1]] |= TYPE_FLAG_BIG_ENDIAN;
            }
        }
    }
    units_check(c, true);
    return c;
}

u32 procedure_find(Program *program, Text name) {
    u32 result = NO_PROCEDURE;
    Entities *e = &program->entities;
    Source *s = &program->source;
    for (u32 entity = 0; entity < e->count && result == NO_PROCEDURE; entity++) {
        // A procedure of the root source module, which is the module 0.
        bool in_root = e->nodes[entity] != 0 && s->file_modules[file_of_node(s, e->nodes[entity])] == 0;
        if (e->kinds[entity] == ENTITY_PROCEDURE && (e->flags[entity] & ENTITY_GLOBAL) && in_root && text_equal(e->names[entity], name)) {
            result = e->procedures[entity];
        }
    }
    return result;
}

Text procedure_name(Program *program, u32 procedure) {
    u32 entity = program->procedure_entities[procedure];
    Text result = entity != 0 ? program->entities.names[entity] : TEXT("(literal)");
    return result;
}

bool compile(Arena *arena, Text root, const Compile_Options *options, Output *diagnostics, Program *program) {
    bool result = compile_load(arena, root, options, diagnostics, program);
    result = result && check(arena, program);
    if (result && (options == NULL || !options->check_only)) result = generate(arena, program);
    return result;
}

bool compile_load(Arena *arena, Text root, const Compile_Options *options, Output *diagnostics, Program *program) {
    memset(program, 0, sizeof(*program));
    source_create(arena, &program->source, diagnostics);
    if (options != NULL) {
        program->source.collections = options->collections;
        program->source.output_folder = options->output_folder;
        program->source.options = options;
    }
    bool result = source_load(arena, &program->source, root);
    // The texts of a build program join the root module, in their order.
    for (u32 i = 0; result && options != NULL && i < options->added_count; i++) {
        result = source_add_root_text(arena, &program->source, options->added_texts[i]) != FILE_MOST;
    }
    return result;
}
