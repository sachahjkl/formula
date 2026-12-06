// The context: its record, the reads of it, and the procedures that keep it
// in r15 (src/md/features/context.md).
#include "checker.h"
#include "data.h"

static u32 record_of_two(Checker *c, const char *name, const char *first, u32 first_type, const char *second, u32 second_type) {
    Types *types = c->types;
    u32 result = type_new(types, KIND_STRUCT);
    types->names[result] = text_of_c(name);
    u32 field = type_field_add(types, text_of_c(first), first_type);
    type_field_add(types, text_of_c(second), second_type);
    types->field_firsts[result] = field;
    types->field_counts[result] = 2;
    type_layout_struct(types, result, 0);
    return result;
}

static void universe_type(Checker *c, u32 type) {
    Text name = c->types->names[type];
    u32 entity = entity_add(c, ENTITY_TYPE, name, 0);
    c->program->entities.states[entity] = ENTITY_RESOLVED;
    c->program->entities.types[entity] = type;
    table_insert(c, c->universe_slots, c->universe_capacity, entity);
    for (u32 m = 0; m < c->module_scope_count; m++) {
        if (module_lookup(c, m, name) != 0) c->module_shadows_universe[m] = 1;
    }
    for (u32 f = 0; f < c->source->file_count; f++) {
        if (c->file_slots[f] != NULL && c->file_counts[f] > 0) c->file_shadows_universe[f] = 1;
    }
}

// The record Context: the base fields, then the fields of each #add_context,
// in the order of the files, which is the order of the source modules.
void context_create(Checker *c) {
    Source *s = c->source;
    Types *types = c->types;
    Program *program = c->program;
    u32 allocator = record_of_two(c, "Allocator", "procedure", TYPE_RAWPTR, "data", TYPE_RAWPTR);
    u32 logger = record_of_two(c, "Logger", "procedure", TYPE_RAWPTR, "data", TYPE_RAWPTR);
    universe_type(c, allocator);
    universe_type(c, logger);
    // assertion_failed(message, place): assert and panic call it, then trap.
    u32 place = place_type(c);
    u32 message = type_field_add(types, TEXT("message"), TYPE_STRING);
    type_field_add(types, TEXT("place"), place);
    u32 handler = type_procedure(types, message, 2, 0, 0, CALL_FORM_CONTEXTLESS);
    u32 context = type_new(types, KIND_STRUCT);
    types->names[context] = TEXT("Context");
    program->context_type = context;
    universe_type(c, context);
    // The types of the added fields first: their checks can add fields.
    u32 added[256];
    u32 added_types[256];
    u32 added_count = 0;
    for (u32 at = 0; c->has_file_expressions && at < c->file_lists.count; at += 2) {
        u32 file = c->file_lists.items[at];
        c->current_file = file;
        u32 declarations = c->file_lists.items[at + 1];
        for (u32 i = 0; i < list_count(s, declarations); i++) {
            u32 node = list_items(s, declarations)[i];
            u32 inner = s->node_kinds[node] == NODE_EXPRESSION_STATEMENT ? s->node_a[node] : 0;
            if (inner == 0 || s->node_kinds[inner] != NODE_TAGGED || !text_equal(token_text(s, s->node_tokens[inner]), TEXT("add_context"))) continue;
            u32 declaration = s->node_a[inner];
            u32 record = s->node_a[declaration];
            u32 type_node = record_field(s, record, 2);
            if (s->node_kinds[declaration] != NODE_DECLARATION || (record_field(s, record, 0) & DECLARATION_CONSTANT) || type_node == 0 ||
                list_count(s, record_field(s, record, 1)) != 1) {
                error_at(c, inner, "#add_context takes one field with its type: #add_context name: T = default");
            } else if (added_count == 256) {
                error_at(c, inner, "the context has 256 added fields at most");
            } else {
                added[added_count] = declaration;
                added_types[added_count] = check_type(c, type_node);
                added_count++;
            }
        }
    }
    u32 first = type_field_add(types, TEXT("allocator"), allocator);
    type_field_add(types, TEXT("temp"), TYPE_RAWPTR);
    type_field_add(types, TEXT("logger"), logger);
    type_field_add(types, TEXT("assertion_failed"), handler);
    type_field_add(types, TEXT("thread_index"), TYPE_U32);
    type_field_add(types, TEXT("user_ptr"), TYPE_RAWPTR);
    type_field_add(types, TEXT("user_index"), TYPE_INT);
    u32 count = 7;
    for (u32 i = 0; i < added_count; i++) {
        u32 record = s->node_a[added[i]];
        u32 name_node = list_items(s, record_field(s, record, 1))[0];
        Text name = token_text(s, s->node_tokens[name_node]);
        for (u32 j = 0; j < count; j++) {
            if (text_equal(types->field_names[first + j], name)) error_at(c, name_node, "the context has a field of this name already");
        }
        u32 field = type_field_add(types, name, added_types[i]);
        types->field_nodes[field] = added[i];
        count++;
    }
    types->field_firsts[context] = first;
    types->field_counts[context] = count;
    type_layout_struct(types, context, 0);
    // The defaults: constants, written into the default context.
    for (u32 i = 0; i < added_count; i++) {
        u32 record = s->node_a[added[i]];
        u32 values = record_field(s, record, 3);
        c->current_file = file_of_node(s, added[i]);
        if (list_count(s, values) == 1) {
            u32 value = list_items(s, values)[0];
            check_value_of_type(c, value, added_types[i], "the default of the field has the type");
            if (!constant_tree(c, value)) {
                error_at(c, value, "the default of a field of the context is a constant");
            } else {
                u32_array_push(c->arena, &program->context_defaults, first + 7 + i);
                u32_array_push(c->arena, &program->context_defaults, value);
            }
        }
    }
    data_context_default(program);
}

void context_read(Checker *c, u32 node) {
    Program *program = c->program;
    if (c->procedure == NO_PROCEDURE) {
        if (!c->in_default_parameter) error_at(c, node, "the context exists inside a procedure");
    } else if (c->push_depth == 0 && program->procedure_context_uses[c->procedure] == 0) {
        program->procedure_context_uses[c->procedure] = node + 1;
    }
}

void context_call(Checker *c, u32 callee_procedure, u32 node) {
    Program *program = c->program;
    if (c->procedure != NO_PROCEDURE && c->push_depth == 0 && callee_procedure != NO_PROCEDURE) {
        U32_Array *calls = c->context_calls != NULL ? c->context_calls : &program->context_calls;
        u32_array_push(c->arena, calls, c->procedure);
        u32_array_push(c->arena, calls, callee_procedure);
        u32_array_push(c->arena, calls, node);
    }
}

// The closure over the calls: a caller of a procedure that reads the context
// outside a push_context reads it too. A procedure of the form "c" or
// "contextless" has no context at its entry, so such a read is a fault.
void context_close(Checker *c) {
    Program *program = c->program;
    Types *types = c->types;
    u32 count = program->procedure_count;
    bool any_use = false;
    for (u32 p = 0; p < count; p++) {
        if (program->procedure_context_uses[p] != 0) {
            any_use = true;
            break;
        }
    }
    if (!any_use) return;
    U32_Array *calls = &program->context_calls;
    u32 call_count = calls->count / 3;
    Temp scratch = scratch_begin(&c->arena, 1);
    // The calls by callee: a counting sort.
    u32 *firsts = ARENA_PUSH_ARRAY(scratch.arena, u32, count + 1);
    u32 *by_callee = ARENA_PUSH_ARRAY(scratch.arena, u32, call_count + 1);
    for (u32 i = 0; i < call_count; i++) firsts[calls->items[3 * i + 1] + 1]++;
    for (u32 p = 0; p < count; p++) firsts[p + 1] += firsts[p];
    u32 *fill = ARENA_PUSH_ARRAY(scratch.arena, u32, count + 1);
    memcpy(fill, firsts, sizeof(u32) * (count + 1));
    for (u32 i = 0; i < call_count; i++) by_callee[fill[calls->items[3 * i + 1]]++] = i;
    u32 *work = ARENA_PUSH_ARRAY(scratch.arena, u32, count + 1);
    u32 work_count = 0;
    for (u32 p = 0; p < count; p++) {
        if (program->procedure_context_uses[p] != 0) work[work_count++] = p;
    }
    while (work_count > 0) {
        u32 callee = work[--work_count];
        for (u32 k = firsts[callee]; k < firsts[callee + 1]; k++) {
            u32 call = by_callee[k];
            u32 caller = calls->items[3 * call];
            if (program->procedure_context_uses[caller] == 0) {
                program->procedure_context_uses[caller] = calls->items[3 * call + 2] + 1;
                work[work_count++] = caller;
            }
        }
    }
    scratch_end(scratch);
    for (u32 p = 0; p < count; p++) {
        u32 form = types->call_forms[program->procedure_types[p]];
        if (program->procedure_context_uses[p] != 0 && form != CALL_FORM_DEFAULT) {
            error_at(c, program->procedure_context_uses[p] - 1, "a procedure of the form \"c\", \"win64\" or \"contextless\" has no context here: read it inside a push_context");
        }
    }
}

// push_context(field = value): the current context with changed fields.
bool push_context_short(Source *s, u32 node) {
    u32 value = s->node_a[node];
    bool result = s->token_kinds[s->node_tokens[node]] == TOKEN_PUSH_CONTEXT && s->node_kinds[value] == NODE_COMPOUND && s->node_a[value] == 0 &&
                  list_count(s, s->node_b[value]) > 0 && s->node_kinds[list_items(s, s->node_b[value])[0]] == NODE_FIELD_VALUE;
    return result;
}

void check_push_context(Checker *c, u32 node) {
    Source *s = c->source;
    Types *types = c->types;
    Program *program = c->program;
    u32 value = s->node_a[node];
    u32 context = program->context_type;
    // context = value is a push_context of the rest of its block (the parser
    // nests it); its value is a whole Context, as in Odin, never the short form.
    bool assignment = s->token_kinds[s->node_tokens[node]] == TOKEN_CONTEXT;
    if (c->procedure == NO_PROCEDURE) error_at(c, node, "push_context comes inside a procedure");
    if (push_context_short(s, node)) {
        // push_context(field = value): the current context with changed fields.
        context_read(c, node);
        u32 elements = s->node_b[value];
        for (u32 i = 0; i < list_count(s, elements); i++) {
            u32 item = list_items(s, elements)[i];
            u32 name_node = s->node_a[item];
            u32 field = s->node_kinds[item] == NODE_FIELD_VALUE && s->node_kinds[name_node] == NODE_NAME ? field_find(types, context, token_text(s, s->node_tokens[name_node])) : 0;
            if (field == 0) {
                error_at(c, item, "the short form of push_context names fields of the context: name = value");
            } else {
                program->node_entities[item] = field;
                check_value_of_type(c, s->node_b[item], types->field_types[field], "the field of the context has the type");
            }
        }
        Operand operand = {MODE_VALUE, context, 0};
        record(c, value, operand);
    } else {
        check_value_of_type(c, value, context, assignment ? "the context takes a Context, and this value has the type" : "push_context takes a Context, and this value has the type");
    }
    if (c->procedure != NO_PROCEDURE) program->procedure_context_pushes[c->procedure] = 1;
    c->push_depth++;
    check_statement(c, s->node_b[node]);
    c->push_depth--;
}
