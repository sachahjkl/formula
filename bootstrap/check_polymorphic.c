// The polymorphism of procedures and records: each set of arguments of the
// type parameters makes one instance, checked with the bindings in scope.
#include "checker.h"

#define BINDING_MOST 32
// Caps recursive polymorphic instantiation (e.g. Box($T) containing Box(^T)).
#define INSTANCE_DEPTH_MAX 64

typedef struct Binding {
    Text name;
    bool is_type;
    u32 type;     // the type, or the type of the constant
    u32 constant; // the constant of a $N
} Binding;

typedef struct Bindings {
    Binding items[BINDING_MOST];
    u32 count;
} Bindings;

bool signature_polymorphic(Source *s, u32 procedure_node) {
    // The nodes of the type of a procedure come first in its range.
    u32 first = record_field(s, s->node_b[procedure_node], 3);
    u32 type_node = s->node_a[procedure_node];
    bool result = false;
    for (u32 i = first; i <= type_node && !result; i++) {
        if (s->node_kinds[i] == NODE_POLYMORPHIC_TYPE) result = true;
    }
    return result;
}

void snapshot_take(Checker *c, u32 procedure) {
    Program *program = c->program;
    Source *s = c->source;
    u32 node = program->procedure_nodes[procedure];
    u32 first = record_field(s, s->node_b[node], 3);
    u32 count = node - first + 1;
    Snapshot *snapshot = ARENA_PUSH_ARRAY(c->arena, Snapshot, 1);
    snapshot->first = first;
    snapshot->count = count;
    snapshot->types = ARENA_PUSH_ARRAY(c->arena, u32, count);
    snapshot->modes = ARENA_PUSH_ARRAY(c->arena, u8, count);
    snapshot->constants = ARENA_PUSH_ARRAY(c->arena, u32, count);
    snapshot->entities = ARENA_PUSH_ARRAY(c->arena, u32, count);
    snapshot->conversions = ARENA_PUSH_ARRAY(c->arena, u32, count);
    memcpy(snapshot->types, program->node_types + first, sizeof(u32) * count);
    memcpy(snapshot->modes, program->node_modes + first, count);
    memcpy(snapshot->constants, program->node_constants + first, sizeof(u32) * count);
    memcpy(snapshot->entities, program->node_entities + first, sizeof(u32) * count);
    memcpy(snapshot->conversions, program->node_conversions + first, sizeof(u32) * count);
    program->procedure_snapshots[procedure] = snapshot;
}

static Binding *binding_find(Bindings *bindings, Text name) {
    Binding *result = NULL;
    for (u32 i = 0; i < bindings->count && result == NULL; i++) {
        if (text_equal(bindings->items[i].name, name)) result = &bindings->items[i];
    }
    return result;
}

static bool bind_type_checked(Checker *c, Bindings *bindings, u32 node, Text name, u32 type, bool report) {
    Binding *found = binding_find(bindings, name);
    bool result = true;
    if (found != NULL) {
        if (!found->is_type || found->type != type) {
            if (report) error_with_type(c, node, "this argument binds the type parameter to another type", type);
            result = false;
        }
    } else if (bindings->count == BINDING_MOST) {
        if (report) error_at(c, node, "a declaration has 32 type parameters at most");
        result = false;
    } else {
        Binding *b = &bindings->items[bindings->count++];
        b->name = name;
        b->is_type = true;
        b->type = type;
        b->constant = 0;
    }
    return result;
}

static bool bind_type(Checker *c, Bindings *bindings, u32 node, Text name, u32 type) {
    return bind_type_checked(c, bindings, node, name, type, true);
}

// $N against a constant of the type: N names it.
static bool bind_constant_checked(Checker *c, Bindings *bindings, u32 node, u32 type, Int128 value, bool report) {
    Source *s = c->source;
    bool result = true;
    if (node != 0 && s->node_kinds[node] == NODE_POLYMORPHIC_TYPE) {
        Text name = token_text(s, s->node_tokens[node]);
        Binding *found = binding_find(bindings, name);
        if (found != NULL) {
            Int128 held = c->program->constants.integers[found->constant];
            if (found->is_type || found->type != type || held.low != value.low || held.high != value.high) {
                if (report) error_at(c, node, "this argument binds the constant parameter to another value");
                result = false;
            }
        } else if (bindings->count < BINDING_MOST) {
            Binding *b = &bindings->items[bindings->count++];
            b->name = name;
            b->is_type = false;
            b->type = type;
            b->constant = constant_integer(c, value);
        }
    }
    return result;
}

static bool interface_match(Checker *c, Bindings *bindings, u32 iface_node, u32 actual_type, u32 argument, bool report);

// Matches the pattern of a parameter type with the type of an argument: each
// $T in the pattern takes the part of the type at its place.
static bool unify_pattern_checked(Checker *c, Bindings *bindings, u32 pattern, u32 type, u32 argument, bool report) {
    Source *s = c->source;
    Types *types = c->types;
    bool result = true;
    switch ((Node_Kind)s->node_kinds[pattern]) {
    case NODE_POLYMORPHIC_TYPE:
        result = bind_type_checked(c, bindings, argument, token_text(s, s->node_tokens[pattern]), type, report);
        // $T/interface S: T is a struct providing every field declared in S.
        // $T/Table($R): the type is an instance of Table too, whose arguments bind.
        if (result && s->node_a[pattern] != 0) {
            if (s->node_b[pattern] & POLYMORPHIC_INTERFACE) {
                result = interface_match(c, bindings, s->node_a[pattern], type, argument, report);
            } else {
                result = unify_pattern_checked(c, bindings, s->node_a[pattern], type, argument, report);
            }
        }
        break;
    case NODE_POINTER_TYPE:
        if (types->kinds[type] == KIND_POINTER) result = unify_pattern_checked(c, bindings, s->node_a[pattern], types->elements[type], argument, report);
        break;
    case NODE_MULTI_POINTER_TYPE:
        if (types->kinds[type] == KIND_MULTI_POINTER) result = unify_pattern_checked(c, bindings, s->node_a[pattern], types->elements[type], argument, report);
        break;
    case NODE_SLICE_TYPE:
        if (types->kinds[type] == KIND_SLICE) result = unify_pattern_checked(c, bindings, s->node_a[pattern], types->elements[type], argument, report);
        break;
    case NODE_BIT_SET_TYPE:
        if (types->kinds[type] == KIND_BIT_SET) {
            result = unify_pattern_checked(c, bindings, s->node_a[pattern], types->elements[type], argument, report);
            if (result && s->node_b[pattern] != 0) result = unify_pattern_checked(c, bindings, s->node_b[pattern], types->bases[type], argument, report);
        }
        break;
    case NODE_ARRAY_TYPE:
        if (types->kinds[type] == KIND_ARRAY && types->bases[type] != 0 && s->node_kinds[s->node_a[pattern]] == NODE_POLYMORPHIC_TYPE) {
            // [$E]T of an enumerated array: E takes the index type, as in Odin.
            u32 index = s->node_a[pattern];
            result = bind_type_checked(c, bindings, argument, token_text(s, s->node_tokens[index]), types->bases[type], report);
            if (result) result = unify_pattern_checked(c, bindings, s->node_b[pattern], types->elements[type], argument, report);
        } else if (types->kinds[type] == KIND_ARRAY) {
            result = bind_constant_checked(c, bindings, s->node_a[pattern], TYPE_INT, int128_from_u64(types->counts[type]), report);
            if (result) result = unify_pattern_checked(c, bindings, s->node_b[pattern], types->elements[type], argument, report);
        }
        break;
    case NODE_TAGGED:
        if (types->kinds[type] == KIND_SIMD && s->node_kinds[s->node_a[pattern]] == NODE_ARRAY_TYPE) {
            u32 inner = s->node_a[pattern];
            result = bind_constant_checked(c, bindings, s->node_a[inner], TYPE_INT, int128_from_u64(types->counts[type]), report);
            if (result) result = unify_pattern_checked(c, bindings, s->node_b[inner], types->elements[type], argument, report);
        }
        break;
    case NODE_CALL: {
        // Pair($T) against an instance of Pair: the arguments of the instance bind.
        u32 callee = s->node_a[pattern];
        u32 entity = s->node_kinds[callee] == NODE_NAME ? scope_lookup(c, token_text(s, s->node_tokens[callee])) : 0;
        // module.Pair($T): the record of the imported source module.
        if (s->node_kinds[callee] == NODE_SELECTOR && s->node_kinds[s->node_a[callee]] == NODE_NAME) {
            u32 imported = scope_lookup(c, token_text(s, s->node_tokens[s->node_a[callee]]));
            if (imported != 0 && c->program->entities.kinds[imported - 1] == ENTITY_MODULE) {
                entity = module_lookup(c, c->program->entities.procedures[imported - 1], token_text(s, s->node_tokens[callee]));
            }
        }
        Program *program = c->program;
        if (entity != 0 && (program->entities.flags[entity - 1] & ENTITY_POLYMORPHIC)) {
            for (u32 i = 0; i + 3 < program->instances.count; i += 4) {
                if (program->instances.items[i] != entity - 1 || program->instances.items[i + 3] != type) continue;
                u32 *words = program->instance_keys.items + program->instances.items[i + 1];
                u32 word_count = program->instances.items[i + 2];
                u32 arguments = s->node_b[pattern];
                u32 at = 0;
                for (u32 a = 0; a < list_count(s, arguments) && at < word_count && result; a++) {
                    u32 argument_pattern = list_items(s, arguments)[a];
                    if (words[at] == 1) {
                        result = unify_pattern_checked(c, bindings, argument_pattern, words[at + 1], argument, report);
                        at += 2;
                    } else {
                        // A constant of the instance keeps its type: an enumeration stays one.
                        Int128 value;
                        value.low = (u64)words[at + 2] | ((u64)words[at + 3] << 32);
                        value.high = (u64)words[at + 4] | ((u64)words[at + 5] << 32);
                        result = bind_constant_checked(c, bindings, argument_pattern, words[at + 1], value, report);
                        at += 6;
                    }
                }
            }
        }
        break;
    }
    default:
        break;
    }
    return result;
}

static bool unify_pattern(Checker *c, Bindings *bindings, u32 pattern, u32 type, u32 argument) {
    return unify_pattern_checked(c, bindings, pattern, type, argument, true);
}

// The words of the key of an instance: each binding as a type, or a constant.
static u32 key_of(Checker *c, Bindings *bindings, u32 *words) {
    Constants *k = &c->program->constants;
    u32 count = 0;
    for (u32 i = 0; i < bindings->count; i++) {
        Binding *b = &bindings->items[i];
        words[count++] = b->is_type ? 1 : 2;
        words[count++] = b->type;
        if (!b->is_type) {
            Int128 v = k->integers[b->constant];
            words[count++] = (u32)v.low;
            words[count++] = (u32)(v.low >> 32);
            words[count++] = (u32)v.high;
            words[count++] = (u32)(v.high >> 32);
        }
    }
    return count;
}

// The instance of the entity with the key, or NO_PROCEDURE.
static u32 instance_find(Checker *c, u32 entity, const u32 *words, u32 count) {
    Program *program = c->program;
    u32 result = NO_PROCEDURE;
    for (u32 i = 0; i + 3 < program->instances.count && result == NO_PROCEDURE; i += 4) {
        if (program->instances.items[i] != entity || program->instances.items[i + 2] != count) continue;
        u32 first = program->instances.items[i + 1];
        if (memcmp(program->instance_keys.items + first, words, sizeof(u32) * count) == 0) result = program->instances.items[i + 3];
    }
    return result;
}

static void instance_add(Checker *c, u32 entity, const u32 *words, u32 count, u32 value) {
    Program *program = c->program;
    u32 first = program->instance_keys.count;
    for (u32 i = 0; i < count; i++) u32_array_push(c->arena, &program->instance_keys, words[i]);
    u32_array_push(c->arena, &program->instances, entity);
    u32_array_push(c->arena, &program->instances, first);
    u32_array_push(c->arena, &program->instances, count);
    u32_array_push(c->arena, &program->instances, value);
}

// The scope of an instance: the declarations of the file and the bindings,
// not the locals of the procedure whose call made it. Those stay in place,
// below the first local that names see, and the bindings go above them.
typedef struct Saved_Scope {
    u32 count;
    u32 first_local;
    u32 local_first;
} Saved_Scope;

static Saved_Scope bindings_enter(Checker *c, Bindings *bindings, Arena *scratch) {
    (void)scratch;
    Saved_Scope result = {c->local_count, c->procedure_first_local, c->local_first};
    c->local_first = c->local_count;
    c->procedure_first_local = c->local_count;
    c->locals[c->local_count++] = 0;
    Entities *e = &c->program->entities;
    for (u32 i = 0; i < bindings->count; i++) {
        Binding *b = &bindings->items[i];
        u32 entity = entity_add(c, b->is_type ? ENTITY_TYPE : ENTITY_CONSTANT, b->name, 0);
        e->states[entity] = ENTITY_RESOLVED;
        e->types[entity] = b->type;
        e->constants[entity] = b->constant;
        c->locals[c->local_count++] = entity;
    }
    c->instance_depth++;
    return result;
}

static void bindings_leave(Checker *c, Saved_Scope saved) {
    c->instance_depth--;
    c->local_count = saved.count;
    c->procedure_first_local = saved.first_local;
    c->local_first = saved.local_first;
}

// The flattened parameters of a declaration: a field and a name for each.
typedef struct Parameter {
    u32 field;
    u32 name;
    u32 flags;
    u32 type_node;
    u32 default_node;
} Parameter;

static u32 parameters_of(Source *s, u32 list, Parameter *out, u32 most) {
    u32 count = 0;
    for (u32 i = 0; i < list_count(s, list); i++) {
        u32 field = list_items(s, list)[i];
        u32 field_record = s->node_a[field];
        u32 names = record_field(s, field_record, 1);
        for (u32 n = 0; n < list_count(s, names) && count < most; n++) {
            out[count].field = field;
            out[count].name = list_items(s, names)[n];
            out[count].flags = record_field(s, field_record, 0);
            out[count].type_node = record_field(s, field_record, 2);
            out[count].default_node = record_field(s, field_record, 3);
            count++;
        }
    }
    return count;
}

// Whether the name is a type parameter of the signature: a $T, or the name of a $N or $T: typeid parameter.
static bool name_is_parameter(Source *s, u32 procedure_node, const Parameter *parameters, u32 parameter_count, Text name) {
    bool result = false;
    for (u32 p = 0; p < parameter_count && !result; p++) {
        if ((parameters[p].flags & FIELD_POLYMORPHIC_NAME) && text_equal(token_text(s, s->node_tokens[parameters[p].name]), name)) result = true;
    }
    u32 first = record_field(s, s->node_b[procedure_node], 3);
    u32 type_node = s->node_a[procedure_node];
    for (u32 i = first; i <= type_node && !result; i++) {
        if (s->node_kinds[i] == NODE_POLYMORPHIC_TYPE && text_equal(token_text(s, s->node_tokens[i]), name)) result = true;
    }
    return result;
}

// A parameter type of a few plain forms that names no type parameter: the
// call can check it before the instance, and give it to its argument.
static bool type_is_plain(Source *s, u32 procedure_node, const Parameter *parameters, u32 parameter_count, u32 node) {
    bool result = false;
    switch ((Node_Kind)s->node_kinds[node]) {
    case NODE_NAME:
        result = !name_is_parameter(s, procedure_node, parameters, parameter_count, token_text(s, s->node_tokens[node]));
        break;
    case NODE_SELECTOR:
        result = s->node_kinds[s->node_a[node]] == NODE_NAME;
        break;
    case NODE_INTEGER:
        result = true;
        break;
    case NODE_POINTER_TYPE:
    case NODE_MULTI_POINTER_TYPE:
    case NODE_SLICE_TYPE:
        result = type_is_plain(s, procedure_node, parameters, parameter_count, s->node_a[node]);
        break;
    case NODE_ARRAY_TYPE:
        result = s->node_a[node] != 0 && type_is_plain(s, procedure_node, parameters, parameter_count, s->node_a[node]) &&
                 type_is_plain(s, procedure_node, parameters, parameter_count, s->node_b[node]);
        break;
    default:
        break;
    }
    return result;
}

// Whether a type or expression AST contains a $T polymorphic pattern.
static bool node_has_polymorphic(Source *s, u32 node) {
    bool result = false;
    if (node != 0) {
        switch ((Node_Kind)s->node_kinds[node]) {
        case NODE_POLYMORPHIC_TYPE:
            result = true;
            break;
        case NODE_POINTER_TYPE:
        case NODE_MULTI_POINTER_TYPE:
        case NODE_SLICE_TYPE:
        case NODE_DISTINCT_TYPE:
        case NODE_TAGGED:
            result = node_has_polymorphic(s, s->node_a[node]);
            break;
        case NODE_ARRAY_TYPE:
            result = node_has_polymorphic(s, s->node_a[node]) || node_has_polymorphic(s, s->node_b[node]);
            break;
        case NODE_CALL: {
            result = node_has_polymorphic(s, s->node_a[node]);
            u32 arguments = s->node_b[node];
            for (u32 i = 0; i < list_count(s, arguments) && !result; i++) {
                result = node_has_polymorphic(s, list_items(s, arguments)[i]);
            }
            break;
        }
        default:
            break;
        }
    }
    return result;
}

// Looks up a polymorphic type declaration (Name or module.Name) in the current
// file scope, resolving it if needed. Gives entity + 1, or 0.
static u32 polymorphic_type_lookup(Checker *c, u32 callee) {
    Source *s = c->source;
    Program *program = c->program;
    u32 entity = 0;
    if (s->node_kinds[callee] == NODE_NAME) {
        entity = scope_lookup(c, token_text(s, s->node_tokens[callee]));
    } else if (s->node_kinds[callee] == NODE_SELECTOR && s->node_kinds[s->node_a[callee]] == NODE_NAME) {
        u32 imported = scope_lookup(c, token_text(s, s->node_tokens[s->node_a[callee]]));
        if (imported != 0 && program->entities.kinds[imported - 1] == ENTITY_MODULE) {
            entity = module_lookup(c, program->entities.procedures[imported - 1], token_text(s, s->node_tokens[callee]));
        }
    }
    if (entity != 0 && program->entities.states[entity - 1] == ENTITY_UNRESOLVED && !c->speculative) {
        resolve_entity(c, entity - 1);
    }
    u32 result = 0;
    if (entity != 0 && program->entities.kinds[entity - 1] == ENTITY_TYPE && (program->entities.flags[entity - 1] & ENTITY_POLYMORPHIC)) {
        result = entity;
    }
    return result;
}

static bool interface_diag_begin(Checker *c, u32 node, u32 actual_type, u32 iface_type, Text iface_name, u32 *offset_out) {
    Source *s = c->source;
    bool active = false;
    if (c->speculative) {
        speculation_fail();
    } else if (!c->unit_waits && node != 0) {
        u32 token = error_node_start(s, node);
        u32 offset = s->token_starts[token];
        *offset_out = offset;
        diagnostic_begin(s, offset, "type ");
        type_print(c->types, actual_type, s->diagnostics);
        output_c(s->diagnostics, " does not satisfy interface ");
        if (iface_type != TYPE_INVALID) type_print(c->types, iface_type, s->diagnostics);
        else output_text(s->diagnostics, iface_name);
        output_c(s->diagnostics, ": ");
        active = true;
    }
    return active;
}

static void interface_diag_end(Checker *c, u32 node, u32 offset) {
    Source *s = c->source;
    diagnostic_end(s, offset, error_node_end(s, node));
    s->error_count++;
}

static void interface_error_not_struct(Checker *c, u32 argument, u32 actual_type, u32 iface_type, Text iface_name) {
    u32 offset = 0;
    if (interface_diag_begin(c, argument, actual_type, iface_type, iface_name, &offset)) {
        output_c(c->source->diagnostics, "not a struct");
        interface_diag_end(c, argument, offset);
    }
}

static void interface_error_missing_field(Checker *c, u32 argument, u32 actual_type, u32 iface_type, Text iface_name, Text field_name) {
    u32 offset = 0;
    if (interface_diag_begin(c, argument, actual_type, iface_type, iface_name, &offset)) {
        output_c(c->source->diagnostics, "missing field '");
        output_text(c->source->diagnostics, field_name);
        output_c(c->source->diagnostics, "'");
        interface_diag_end(c, argument, offset);
    }
}

static void interface_error_field_type(Checker *c, u32 argument, u32 actual_type, u32 iface_type, Text iface_name, Text field_name, u32 actual_ft, u32 expected_ft, const char *expected_kind) {
    u32 offset = 0;
    if (interface_diag_begin(c, argument, actual_type, iface_type, iface_name, &offset)) {
        output_c(c->source->diagnostics, "field '");
        output_text(c->source->diagnostics, field_name);
        output_c(c->source->diagnostics, "' has type ");
        type_print(c->types, actual_ft, c->source->diagnostics);
        output_c(c->source->diagnostics, ", expected ");
        if (expected_ft != TYPE_INVALID) type_print(c->types, expected_ft, c->source->diagnostics);
        else output_c(c->source->diagnostics, expected_kind != NULL ? expected_kind : "a matching type");
        interface_diag_end(c, argument, offset);
    }
}

static void interface_error_where(Checker *c, u32 argument, u32 actual_type, Text iface_name) {
    u32 offset = 0;
    if (interface_diag_begin(c, argument, actual_type, TYPE_INVALID, iface_name, &offset)) {
        output_c(c->source->diagnostics, "where clause failed");
        interface_diag_end(c, argument, offset);
    }
}

// Concrete struct interface check: actual_type is a struct providing every
// field declared in iface_type (directly or through using) with an identical type.
static bool interface_match_struct(Checker *c, u32 iface_type, u32 actual_type, u32 argument, bool report) {
    Types *types = c->types;
    bool result = false;
    if (iface_type == TYPE_INVALID || actual_type == TYPE_INVALID) {
        result = false;
    } else if (types->kinds[iface_type] != KIND_STRUCT) {
        if (report) error_with_type(c, argument, "an interface constraint takes a struct type, not", iface_type);
    } else if (types->kinds[actual_type] != KIND_STRUCT) {
        if (report) interface_error_not_struct(c, argument, actual_type, iface_type, (Text){NULL, 0});
    } else {
        result = true;
        u32 first = types->field_firsts[iface_type];
        u32 count = types->field_counts[iface_type];
        for (u32 i = 0; i < count && result; i++) {
            Text name = types->field_names[first + i];
            u32 expected_ft = types->field_types[first + i];
            u32 found = field_find_reachable(types, actual_type, name);
            if (found == 0) {
                if (report) interface_error_missing_field(c, argument, actual_type, iface_type, (Text){NULL, 0}, name);
                result = false;
            } else if (types->field_types[found] != expected_ft) {
                if (report) interface_error_field_type(c, argument, actual_type, iface_type, (Text){NULL, 0}, name, types->field_types[found], expected_ft, NULL);
                result = false;
            }
        }
    }
    return result;
}

static u32 template_param_find(Source *s, const Parameter *formal, u32 formal_count, Text name) {
    u32 result = formal_count;
    for (u32 p = 0; p < formal_count && result == formal_count; p++) {
        if (text_equal(token_text(s, s->node_tokens[formal[p].name]), name)) result = p;
    }
    return result;
}

static bool template_param_is_typeid(Source *s, const Parameter *param) {
    return param->type_node != 0 && s->node_kinds[param->type_node] == NODE_TYPEID_TYPE;
}

// Whether every formal template parameter referenced inside node is already bound.
static bool template_node_params_bound(Source *s, const Parameter *formal, u32 formal_count, Bindings *bindings, u32 node) {
    bool result = true;
    if (node != 0) {
        switch ((Node_Kind)s->node_kinds[node]) {
        case NODE_NAME: {
            Text name = token_text(s, s->node_tokens[node]);
            u32 p = template_param_find(s, formal, formal_count, name);
            if (p < formal_count) result = binding_find(bindings, name) != NULL;
            break;
        }
        case NODE_POINTER_TYPE:
        case NODE_MULTI_POINTER_TYPE:
        case NODE_SLICE_TYPE:
        case NODE_DISTINCT_TYPE:
        case NODE_TAGGED:
            result = template_node_params_bound(s, formal, formal_count, bindings, s->node_a[node]);
            break;
        case NODE_ARRAY_TYPE:
            result = template_node_params_bound(s, formal, formal_count, bindings, s->node_a[node]) &&
                     template_node_params_bound(s, formal, formal_count, bindings, s->node_b[node]);
            break;
        case NODE_CALL: {
            u32 arguments = s->node_b[node];
            for (u32 i = 0; i < list_count(s, arguments) && result; i++) {
                result = template_node_params_bound(s, formal, formal_count, bindings, list_items(s, arguments)[i]);
            }
            break;
        }
        default:
            break;
        }
    }
    return result;
}

// Recursively deduces formal template parameters from one field's AST type
// pattern against the actual field type of the candidate struct.
static bool template_unify_field(Checker *c, const Parameter *formal, u32 formal_count, Bindings *tb, u32 pattern, u32 actual, const char **expected_kind) {
    Source *s = c->source;
    Types *types = c->types;
    Program *program = c->program;
    bool result = true;
    switch ((Node_Kind)s->node_kinds[pattern]) {
    case NODE_NAME: {
        Text name = token_text(s, s->node_tokens[pattern]);
        u32 p = template_param_find(s, formal, formal_count, name);
        if (p < formal_count && template_param_is_typeid(s, &formal[p])) {
            result = bind_type_checked(c, tb, 0, name, actual, false);
        }
        break;
    }
    case NODE_POINTER_TYPE:
        if (types->kinds[actual] != KIND_POINTER) {
            *expected_kind = "a pointer";
            result = false;
        } else {
            result = template_unify_field(c, formal, formal_count, tb, s->node_a[pattern], types->elements[actual], expected_kind);
        }
        break;
    case NODE_MULTI_POINTER_TYPE:
        if (types->kinds[actual] != KIND_MULTI_POINTER) {
            *expected_kind = "a multi-pointer";
            result = false;
        } else {
            result = template_unify_field(c, formal, formal_count, tb, s->node_a[pattern], types->elements[actual], expected_kind);
        }
        break;
    case NODE_SLICE_TYPE:
        if (types->kinds[actual] != KIND_SLICE) {
            *expected_kind = "a slice";
            result = false;
        } else {
            result = template_unify_field(c, formal, formal_count, tb, s->node_a[pattern], types->elements[actual], expected_kind);
        }
        break;
    case NODE_ARRAY_TYPE:
        if (types->kinds[actual] != KIND_ARRAY) {
            *expected_kind = "an array";
            result = false;
        } else {
            u32 count_node = s->node_a[pattern];
            if (count_node != 0 && s->node_kinds[count_node] == NODE_NAME) {
                Text name = token_text(s, s->node_tokens[count_node]);
                u32 p = template_param_find(s, formal, formal_count, name);
                if (p < formal_count) {
                    if (template_param_is_typeid(s, &formal[p])) {
                        if (types->bases[actual] == 0) {
                            *expected_kind = "an enumerated array";
                            result = false;
                        } else {
                            result = bind_type_checked(c, tb, 0, name, types->bases[actual], false);
                        }
                    } else if (types->bases[actual] != 0) {
                        *expected_kind = "a fixed-count array";
                        result = false;
                    } else {
                        Binding *found = binding_find(tb, name);
                        Int128 count_val = int128_from_u64(types->counts[actual]);
                        if (found != NULL) {
                            Int128 held = program->constants.integers[found->constant];
                            if (found->is_type || held.low != count_val.low || held.high != count_val.high) result = false;
                        } else if (tb->count < BINDING_MOST) {
                            Binding *b = &tb->items[tb->count++];
                            b->name = name;
                            b->is_type = false;
                            b->type = TYPE_INT;
                            b->constant = constant_integer(c, count_val);
                        }
                    }
                }
            }
            if (result) result = template_unify_field(c, formal, formal_count, tb, s->node_b[pattern], types->elements[actual], expected_kind);
        }
        break;
    case NODE_TAGGED:
        if (text_equal(token_text(s, s->node_tokens[pattern]), TEXT("simd")) && s->node_kinds[s->node_a[pattern]] == NODE_ARRAY_TYPE) {
            if (types->kinds[actual] != KIND_SIMD) {
                *expected_kind = "a #simd vector";
                result = false;
            } else {
                u32 inner = s->node_a[pattern];
                u32 count_node = s->node_a[inner];
                if (count_node != 0 && s->node_kinds[count_node] == NODE_NAME) {
                    Text name = token_text(s, s->node_tokens[count_node]);
                    u32 p = template_param_find(s, formal, formal_count, name);
                    if (p < formal_count && !template_param_is_typeid(s, &formal[p])) {
                        Binding *found = binding_find(tb, name);
                        Int128 count_val = int128_from_u64(types->counts[actual]);
                        if (found != NULL) {
                            Int128 held = program->constants.integers[found->constant];
                            if (found->is_type || held.low != count_val.low || held.high != count_val.high) result = false;
                        } else if (tb->count < BINDING_MOST) {
                            Binding *b = &tb->items[tb->count++];
                            b->name = name;
                            b->is_type = false;
                            b->type = TYPE_INT;
                            b->constant = constant_integer(c, count_val);
                        }
                    }
                }
                if (result) result = template_unify_field(c, formal, formal_count, tb, s->node_b[inner], types->elements[actual], expected_kind);
            }
        }
        break;
    case NODE_CALL: {
        u32 nested = polymorphic_type_lookup(c, s->node_a[pattern]);
        if (nested != 0) {
            bool matched_instance = false;
            for (u32 i = 0; i + 3 < program->instances.count && !matched_instance; i += 4) {
                if (program->instances.items[i] != nested - 1 || program->instances.items[i + 3] != actual) continue;
                matched_instance = true;
                u32 *words = program->instance_keys.items + program->instances.items[i + 1];
                u32 word_count = program->instances.items[i + 2];
                u32 args = s->node_b[pattern];
                u32 at = 0;
                for (u32 a = 0; a < list_count(s, args) && at < word_count && result; a++) {
                    u32 arg_node = list_items(s, args)[a];
                    if (words[at] == 1) {
                        result = template_unify_field(c, formal, formal_count, tb, arg_node, words[at + 1], expected_kind);
                        at += 2;
                    } else {
                        if (s->node_kinds[arg_node] == NODE_NAME) {
                            Text name = token_text(s, s->node_tokens[arg_node]);
                            u32 p = template_param_find(s, formal, formal_count, name);
                            if (p < formal_count && !template_param_is_typeid(s, &formal[p])) {
                                Int128 val;
                                val.low = (u64)words[at + 2] | ((u64)words[at + 3] << 32);
                                val.high = (u64)words[at + 4] | ((u64)words[at + 5] << 32);
                                Binding *found = binding_find(tb, name);
                                if (found != NULL) {
                                    Int128 held = program->constants.integers[found->constant];
                                    if (found->is_type || found->type != words[at + 1] || held.low != val.low || held.high != val.high) result = false;
                                } else if (tb->count < BINDING_MOST) {
                                    Binding *b = &tb->items[tb->count++];
                                    b->name = name;
                                    b->is_type = false;
                                    b->type = words[at + 1];
                                    b->constant = constant_integer(c, val);
                                }
                            }
                        }
                        at += 6;
                    }
                }
            }
            if (!matched_instance) {
                *expected_kind = "a matching record instance";
                result = false;
            }
        }
        break;
    }
    default:
        break;
    }
    return result;
}

// Evaluates a template field type with tb in scope, returning TYPE_INVALID on failure.
static u32 template_eval_type(Checker *c, u32 template_file, Bindings *tb, u32 type_node) {
    Temp scratch = scratch_begin(&c->arena, 1);
    u32 saved_file = c->current_file;
    bool saved_waits = c->unit_waits;
    c->unit_waits = true;
    Saved_Scope saved = bindings_enter(c, tb, scratch.arena);
    c->current_file = template_file;
    u32 result = check_type(c, type_node);
    c->current_file = saved_file;
    bindings_leave(c, saved);
    c->unit_waits = saved_waits;
    scratch_end(scratch);
    return result;
}

// Polymorphic struct interface check: $T/interface Slice_Like($E).
// Deduces template parameters from T's fields, unifies them with the call
// arguments into the procedure's bindings, and verifies all fields and where clauses.
static bool interface_match_template(Checker *c, Bindings *bindings, u32 call_node, u32 template_entity, u32 actual_type, u32 argument, bool report) {
    Source *s = c->source;
    Types *types = c->types;
    Program *program = c->program;
    Entities *e = &program->entities;
    u32 struct_node = e->constants[template_entity];
    Text template_name = e->names[template_entity];
    bool result = false;
    if (actual_type == TYPE_INVALID) {
        result = false;
    } else if (c->speculative) {
        speculation_fail();
    } else if (s->node_kinds[struct_node] != NODE_STRUCT_TYPE) {
        if (report) error_at(c, argument, "an interface constraint takes a struct type");
    } else if (types->kinds[actual_type] != KIND_STRUCT) {
        if (report) interface_error_not_struct(c, argument, actual_type, TYPE_INVALID, template_name);
    } else {
        u32 proc_file = c->current_file;
        u32 template_file = file_of_node(s, struct_node);
        u32 parameter_list = record_field(s, s->node_a[struct_node], 1);
        Parameter formal[64];
        u32 formal_count = parameters_of(s, parameter_list, formal, 64);
        u32 call_args = s->node_b[call_node];
        u32 arg_count = list_count(s, call_args);
        u32 needed = 0;
        for (u32 p = 0; p < formal_count; p++) {
            if (formal[p].default_node == 0) needed = p + 1;
        }
        bool ok = arg_count >= needed && arg_count <= formal_count;
        if (!ok && report) error_at(c, argument, "the interface takes one argument for each of its parameters with no default value");

        Bindings tb = {0};
        // Pre-bind concrete (non-$) call arguments before walking fields so
        // mismatches report the exact expected type.
        for (u32 p = 0; p < arg_count && ok; p++) {
            u32 arg_node = list_items(s, call_args)[p];
            if (node_has_polymorphic(s, arg_node)) continue;
            Text formal_name = token_text(s, s->node_tokens[formal[p].name]);
            Temp scratch = scratch_begin(&c->arena, 1);
            bool saved_waits = c->unit_waits;
            if (!report) c->unit_waits = true;
            Saved_Scope saved = bindings_enter(c, bindings, scratch.arena);
            c->current_file = proc_file;
            if (template_param_is_typeid(s, &formal[p])) {
                u32 t = check_type(c, arg_node);
                if (t == TYPE_INVALID) ok = false;
                else ok = bind_type_checked(c, &tb, argument, formal_name, t, report);
            } else {
                Operand op = check_expression(c, arg_node, TYPE_INVALID);
                if (op.mode != MODE_CONSTANT || program->constants.kinds[op.constant] != CONSTANT_INTEGER) {
                    if (report) error_at(c, argument, "this interface parameter takes a constant");
                    ok = false;
                } else if (tb.count < BINDING_MOST) {
                    Binding *b = &tb.items[tb.count++];
                    b->name = formal_name;
                    b->is_type = false;
                    b->type = type_default(types, op.type);
                    b->constant = op.constant;
                }
            }
            bindings_leave(c, saved);
            c->unit_waits = saved_waits;
            scratch_end(scratch);
        }

        // Step 1: check every declared field exists in actual_type and deduce
        // template parameters from the field shapes.
        u32 fields = record_field(s, s->node_a[struct_node], 3);
        c->current_file = template_file;
        for (u32 i = 0; i < list_count(s, fields) && ok; i++) {
            u32 field = list_items(s, fields)[i];
            u32 field_record = s->node_a[field];
            u32 names = record_field(s, field_record, 1);
            u32 type_node = record_field(s, field_record, 2);
            for (u32 n = 0; n < list_count(s, names) && ok; n++) {
                Text field_name = token_text(s, s->node_tokens[list_items(s, names)[n]]);
                u32 found = field_find_reachable(types, actual_type, field_name);
                if (found == 0) {
                    if (report) interface_error_missing_field(c, argument, actual_type, TYPE_INVALID, template_name, field_name);
                    ok = false;
                } else if (type_node != 0) {
                    u32 actual_ft = types->field_types[found];
                    const char *expected_kind = NULL;
                    if (!template_unify_field(c, formal, formal_count, &tb, type_node, actual_ft, &expected_kind)) {
                        if (report) {
                            u32 expected_ft = TYPE_INVALID;
                            if (template_node_params_bound(s, formal, formal_count, &tb, type_node)) {
                                expected_ft = template_eval_type(c, template_file, &tb, type_node);
                            }
                            interface_error_field_type(c, argument, actual_type, TYPE_INVALID, template_name, field_name, actual_ft, expected_ft, expected_kind);
                        }
                        ok = false;
                    }
                }
            }
        }

        // Fill any remaining unbound formal parameters that have default values.
        for (u32 p = 0; p < formal_count && ok; p++) {
            Text formal_name = token_text(s, s->node_tokens[formal[p].name]);
            if (binding_find(&tb, formal_name) != NULL) continue;
            if (formal[p].default_node != 0) {
                Temp scratch = scratch_begin(&c->arena, 1);
                bool saved_waits = c->unit_waits;
                if (!report) c->unit_waits = true;
                Saved_Scope saved = bindings_enter(c, &tb, scratch.arena);
                c->current_file = template_file;
                if (template_param_is_typeid(s, &formal[p])) {
                    u32 t = check_type(c, formal[p].default_node);
                    if (t == TYPE_INVALID) ok = false;
                    else ok = bind_type_checked(c, &tb, argument, formal_name, t, report);
                } else {
                    Operand op = check_expression(c, formal[p].default_node, TYPE_INVALID);
                    if (op.mode != MODE_CONSTANT || program->constants.kinds[op.constant] != CONSTANT_INTEGER) {
                        ok = false;
                    } else if (tb.count < BINDING_MOST) {
                        Binding *b = &tb.items[tb.count++];
                        b->name = formal_name;
                        b->is_type = false;
                        b->type = type_default(types, op.type);
                        b->constant = op.constant;
                    }
                }
                bindings_leave(c, saved);
                c->unit_waits = saved_waits;
                scratch_end(scratch);
            } else {
                if (report) error_at(c, argument, "could not deduce all type parameters of this interface");
                ok = false;
            }
        }

        // Step 2: verify every declared field's full resolved type and where clauses.
        if (ok) {
            Temp scratch = scratch_begin(&c->arena, 1);
            bool saved_waits = c->unit_waits;
            if (!report) c->unit_waits = true;
            Saved_Scope saved = bindings_enter(c, &tb, scratch.arena);
            c->current_file = template_file;
            for (u32 i = 0; i < list_count(s, fields) && ok; i++) {
                u32 field = list_items(s, fields)[i];
                u32 field_record = s->node_a[field];
                u32 names = record_field(s, field_record, 1);
                u32 type_node = record_field(s, field_record, 2);
                u32 expected_ft = type_node != 0 ? check_type(c, type_node) : TYPE_INVALID;
                for (u32 n = 0; n < list_count(s, names) && ok; n++) {
                    Text field_name = token_text(s, s->node_tokens[list_items(s, names)[n]]);
                    u32 found = field_find_reachable(types, actual_type, field_name);
                    u32 actual_ft = found != 0 ? types->field_types[found] : TYPE_INVALID;
                    if (expected_ft == TYPE_INVALID || actual_ft != expected_ft) {
                        if (report) interface_error_field_type(c, argument, actual_type, TYPE_INVALID, template_name, field_name, actual_ft, expected_ft, NULL);
                        ok = false;
                    }
                }
            }
            u32 where = record_field(s, s->node_a[struct_node], 2);
            for (u32 i = 0; i < list_count(s, where) && ok; i++) {
                Operand cond = check_expression(c, list_items(s, where)[i], TYPE_BOOL);
                if (cond.mode != MODE_CONSTANT || program->constants.integers[cond.constant].low == 0) {
                    if (report) interface_error_where(c, argument, actual_type, template_name);
                    ok = false;
                }
            }
            bindings_leave(c, saved);
            c->unit_waits = saved_waits;
            scratch_end(scratch);
        }

        // Step 3: propagate deduced template parameters into the procedure's bindings.
        c->current_file = proc_file;
        for (u32 p = 0; p < arg_count && ok; p++) {
            u32 arg_pattern = list_items(s, call_args)[p];
            if (!node_has_polymorphic(s, arg_pattern)) continue;
            Text formal_name = token_text(s, s->node_tokens[formal[p].name]);
            Binding *deduced = binding_find(&tb, formal_name);
            if (deduced == NULL) {
                ok = false;
            } else if (deduced->is_type) {
                ok = unify_pattern_checked(c, bindings, arg_pattern, deduced->type, argument, report);
            } else {
                ok = bind_constant_checked(c, bindings, arg_pattern, deduced->type, program->constants.integers[deduced->constant], report);
            }
        }
        result = ok;
    }
    return result;
}

static bool interface_match(Checker *c, Bindings *bindings, u32 iface_node, u32 actual_type, u32 argument, bool report) {
    Source *s = c->source;
    bool result = false;
    u32 saved_first = c->local_first;
    c->local_first = c->local_count;
    u32 template_entity = s->node_kinds[iface_node] == NODE_CALL ? polymorphic_type_lookup(c, s->node_a[iface_node]) : 0;
    if (template_entity != 0) {
        c->local_first = saved_first;
        result = interface_match_template(c, bindings, iface_node, template_entity - 1, actual_type, argument, report);
    } else {
        // Concrete struct interface (named, unnamed, or imported).
        u32 iface_type = TYPE_INVALID;
        if (bindings->count > 0 && !c->speculative) {
            Temp scratch = scratch_begin(&c->arena, 1);
            bool saved_waits = c->unit_waits;
            if (!report) c->unit_waits = true;
            Saved_Scope saved = bindings_enter(c, bindings, scratch.arena);
            iface_type = check_type(c, iface_node);
            bindings_leave(c, saved);
            c->unit_waits = saved_waits;
            scratch_end(scratch);
        } else {
            bool saved_waits = c->unit_waits;
            if (!report) c->unit_waits = true;
            iface_type = check_type(c, iface_node);
            c->unit_waits = saved_waits;
        }
        c->local_first = saved_first;
        result = interface_match_struct(c, iface_type, actual_type, argument, report);
    }
    return result;
}

// Whether the type has the shape of the pattern of a parameter type: a
// pointer for ^$T, an instance of Table for Table($R), or a struct satisfying
// $T/interface S. A plain part of the pattern matches: the call checks it after.
static bool pattern_matches(Checker *c, Bindings *bindings, u32 pattern, u32 type) {
    Source *s = c->source;
    Types *types = c->types;
    Program *program = c->program;
    bool result = true;
    switch ((Node_Kind)s->node_kinds[pattern]) {
    case NODE_POLYMORPHIC_TYPE: {
        Text name = token_text(s, s->node_tokens[pattern]);
        if (s->node_a[pattern] != 0) {
            if (s->node_b[pattern] & POLYMORPHIC_INTERFACE) {
                result = bind_type_checked(c, bindings, 0, name, type, false);
                if (result) result = interface_match(c, bindings, s->node_a[pattern], type, 0, false);
            } else {
                result = pattern_matches(c, bindings, s->node_a[pattern], type);
            }
        } else if (binding_find(bindings, name) == NULL) {
            bind_type_checked(c, bindings, 0, name, type, false);
        }
        break;
    }
    case NODE_POINTER_TYPE:
        result = types->kinds[type] == KIND_POINTER && pattern_matches(c, bindings, s->node_a[pattern], types->elements[type]);
        break;
    case NODE_MULTI_POINTER_TYPE:
        result = types->kinds[type] == KIND_MULTI_POINTER && pattern_matches(c, bindings, s->node_a[pattern], types->elements[type]);
        break;
    case NODE_SLICE_TYPE:
        result = types->kinds[type] == KIND_SLICE && pattern_matches(c, bindings, s->node_a[pattern], types->elements[type]);
        break;
    case NODE_BIT_SET_TYPE:
        result = types->kinds[type] == KIND_BIT_SET && pattern_matches(c, bindings, s->node_a[pattern], types->elements[type]);
        break;
    case NODE_ARRAY_TYPE:
        result = types->kinds[type] == KIND_ARRAY && pattern_matches(c, bindings, s->node_b[pattern], types->elements[type]);
        break;
    case NODE_CALL: {
        u32 callee = s->node_a[pattern];
        u32 entity = s->node_kinds[callee] == NODE_NAME ? scope_lookup(c, token_text(s, s->node_tokens[callee])) : 0;
        if (entity != 0 && (program->entities.flags[entity - 1] & ENTITY_POLYMORPHIC)) {
            result = false;
            for (u32 i = 0; i + 3 < program->instances.count && !result; i += 4) {
                if (program->instances.items[i] == entity - 1 && program->instances.items[i + 3] == type) result = true;
            }
        }
        break;
    }
    default:
        break;
    }
    return result;
}

// Whether the arguments of a call fit the shapes and interfaces of the
// parameters of a polymorphic procedure, so that a group can choose it.
bool polymorphic_fits(Checker *c, u32 entity, u32 arguments, const Operand *operands, u32 count) {
    Source *s = c->source;
    Types *types = c->types;
    u32 procedure_node = c->program->entities.constants[entity];
    u32 type_node = s->node_a[procedure_node];
    Parameter parameters[256];
    u32 parameter_count = parameters_of(s, record_field(s, s->node_a[type_node], 1), parameters, 256);
    u32 call_file = c->current_file;
    u32 saved_first = c->local_first;
    c->current_file = file_of_node(s, procedure_node);
    c->local_first = c->local_count;
    Bindings bindings = {0};
    bool result = true;
    for (u32 i = 0; i < count && result; i++) {
        u32 argument = list_items(s, arguments)[i];
        u32 index = i;
        if (s->node_kinds[argument] == NODE_FIELD_VALUE) {
            Text name = token_text(s, s->node_tokens[s->node_a[argument]]);
            index = parameter_count;
            for (u32 p = 0; p < parameter_count; p++) {
                if (text_equal(token_text(s, s->node_tokens[parameters[p].name]), name)) index = p;
            }
        }
        if (index >= parameter_count) {
            // Past the last parameter: only a variadic one takes it.
            result = false;
            for (u32 p = 0; p < parameter_count; p++) {
                if (parameters[p].flags & FIELD_VARIADIC) {
                    result = true;
                    break;
                }
            }
        } else if (operands[i].mode == MODE_TYPE && (parameters[index].flags & FIELD_POLYMORPHIC_NAME) &&
                   parameters[index].type_node != 0 && s->node_kinds[parameters[index].type_node] == NODE_TYPEID_TYPE) {
            result = bind_type_checked(c, &bindings, 0, token_text(s, s->node_tokens[parameters[index].name]), operands[i].type, false);
            if (result && (s->node_b[parameters[index].type_node] & POLYMORPHIC_INTERFACE)) {
                result = interface_match(c, &bindings, s->node_a[parameters[index].type_node], operands[i].type, 0, false);
            }
        } else if (operands[i].mode != MODE_INVALID && operands[i].mode != MODE_TYPE && parameters[index].type_node != 0 &&
                   !(parameters[index].flags & (FIELD_POLYMORPHIC_NAME | FIELD_VARIADIC))) {
            result = pattern_matches(c, &bindings, parameters[index].type_node, type_default(types, operands[i].type));
        }
    }
    c->current_file = call_file;
    c->local_first = saved_first;
    return result;
}

// The instance of the procedure for the bindings: from the table of
// instances, or checked now in the file of the declaration.
static u32 instance_make(Checker *c, u32 entity, Bindings *bindings, u32 call_file) {
    Source *s = c->source;
    Program *program = c->program;
    u32 procedure_node = program->entities.constants[entity];
    u32 type_node = s->node_a[procedure_node];
    u32 words[BINDING_MOST * 6];
    u32 word_count = key_of(c, bindings, words);
    u32 procedure = instance_find(c, entity, words, word_count);
    if (procedure == NO_PROCEDURE) {
        if (c->instance_depth >= INSTANCE_DEPTH_MAX) {
            error_at(c, procedure_node, "polymorphic instantiation exceeds the maximum nesting depth");
        } else {
            Temp scratch = scratch_begin(&c->arena, 1);
            Saved_Scope saved = bindings_enter(c, bindings, scratch.arena);
            bool saved_skip = c->skip_compile_time_parameters;
            c->skip_compile_time_parameters = true;
            c->current_file = file_of_node(s, procedure_node);
            u32 type = check_procedure_type(c, type_node);
            c->skip_compile_time_parameters = saved_skip;
            // The where clauses, with the bindings: each is a true constant.
            u32 where = record_field(s, s->node_b[procedure_node], 2);
            bool where_ok = true;
            for (u32 i = 0; i < list_count(s, where); i++) {
                u32 clause = list_items(s, where)[i];
                Operand condition = check_expression(c, clause, TYPE_BOOL);
                if (condition.mode != MODE_CONSTANT || program->constants.integers[condition.constant].low == 0) {
                    error_at(c, clause, "this where clause does not hold for the arguments of this call");
                    where_ok = false;
                }
            }
            if (where_ok) {
                procedure = procedure_register(c, procedure_node, entity, type);
                // A speculation fails here and its procedure is the slot of trash:
                // the shared table of instances must never name it.
                if (!c->speculative) {
                    instance_add(c, entity, words, word_count, procedure);
                    check_procedure_body(c, procedure);
                }
            }
            c->current_file = call_file;
            bindings_leave(c, saved);
            scratch_end(scratch);
        }
    }
    return procedure;
}

// A polymorphic procedure given where a procedure type is expected: each
// parameter type of the declaration unifies with the one of the expected
// type, as in Odin. The node then names the instance.
void instantiate_procedure_value(Checker *c, u32 node, u32 entity, u32 expected, Operand *result) {
    Source *s = c->source;
    Types *types = c->types;
    Program *program = c->program;
    u32 procedure_node = program->entities.constants[entity];
    u32 type_node = s->node_a[procedure_node];
    u32 parameter_list = record_field(s, s->node_a[type_node], 1);
    Parameter parameters[256];
    u32 parameter_count = parameters_of(s, parameter_list, parameters, 256);
    u32 call_file = c->current_file;
    u32 first = types->field_firsts[expected];
    bool ok = parameter_count == types->field_counts[expected];
    Bindings bindings = {0};
    c->current_file = file_of_node(s, procedure_node);
    for (u32 p = 0; p < parameter_count && ok; p++) {
        // A $N parameter takes a constant, which no procedure type gives.
        if ((parameters[p].flags & FIELD_POLYMORPHIC_NAME) || parameters[p].type_node == 0) ok = false;
        else ok = unify_pattern(c, &bindings, parameters[p].type_node, types->field_types[first + p], node);
    }
    c->current_file = call_file;
    u32 procedure = ok ? instance_make(c, entity, &bindings, call_file) : NO_PROCEDURE;
    Operand operand = {MODE_INVALID, TYPE_INVALID, 0};
    if (procedure != NO_PROCEDURE) {
        operand.mode = MODE_VALUE;
        operand.type = program->procedure_types[procedure];
        // node_constants holds the instance, as for the callee of a call.
        operand.constant = procedure + 1;
        record(c, node, operand);
    } else {
        error_with_type(c, node, "the parameters of this polymorphic procedure do not take the ones of the type", expected);
    }
    *result = operand;
}

u32 instantiate_procedure(Checker *c, u32 call, u32 callee, u32 entity, Operand *result) {
    Source *s = c->source;
    Types *types = c->types;
    Program *program = c->program;
    Entities *e = &program->entities;
    u32 procedure_node = e->constants[entity];
    u32 type_node = s->node_a[procedure_node];
    u32 parameter_list = record_field(s, s->node_a[type_node], 1);
    Parameter parameters[256];
    u32 parameter_count = parameters_of(s, parameter_list, parameters, 256);
    u32 arguments = s->node_b[call];
    u32 argument_count = list_count(s, arguments);
    u32 given[256];
    for (u32 i = 0; i < parameter_count; i++) given[i] = 0;
    // The arguments check in the file of the call; the parameters, the
    // signature and the where clauses in the file of the declaration, whose
    // imports they name.
    u32 call_file = c->current_file;
    u32 declaration_file = file_of_node(s, procedure_node);
    bool ok = true;
    // A variadic parameter ..T takes the positional arguments from its place on.
    u32 variadic = 0xFFFFFFFFu;
    for (u32 p = 0; p < parameter_count; p++) {
        if (parameters[p].flags & FIELD_VARIADIC) {
            variadic = p;
            break;
        }
    }
    // The arguments by position and by name, as for any call.
    for (u32 i = 0; i < argument_count && ok; i++) {
        u32 argument = list_items(s, arguments)[i];
        u32 index = i >= variadic ? variadic : i;
        u32 value = argument;
        if (s->node_kinds[argument] == NODE_FIELD_VALUE) {
            Text name = token_text(s, s->node_tokens[s->node_a[argument]]);
            index = parameter_count;
            for (u32 p = 0; p < parameter_count; p++) {
                if (text_equal(token_text(s, s->node_tokens[parameters[p].name]), name)) index = p;
            }
            value = s->node_b[argument];
        }
        if (index >= parameter_count) {
            error_at(c, argument, "the procedure has no parameter for this argument");
            ok = false;
        } else if (index != variadic || given[index] == 0) {
            given[index] = value;
        }
    }
    // The bindings: from $T: typeid and $N: int, then from concrete argument types,
    // then from untyped argument types (so f(0, u32(1)) binds $T = u32, not int).
    Bindings bindings = {0};
    bool deferred[256];
    for (u32 i = 0; i < parameter_count; i++) deferred[i] = false;
    for (u32 p = 0; p < parameter_count && ok; p++) {
        u32 value = given[p];
        if (value == 0) {
            if (parameters[p].default_node == 0 && p != variadic) {
                error_at(c, call, "an argument is missing: this parameter has no default value");
                ok = false;
            }
        } else if (parameters[p].flags & FIELD_POLYMORPHIC_NAME) {
            Text name = token_text(s, s->node_tokens[parameters[p].name]);
            // $form: Form gives its type to the argument, so .Name finds its member.
            u32 place = TYPE_INVALID;
            bool typed = parameters[p].type_node != 0 && s->node_kinds[parameters[p].type_node] != NODE_TYPEID_TYPE;
            if (typed && type_is_plain(s, procedure_node, parameters, parameter_count, parameters[p].type_node)) {
                u32 saved_first = c->local_first;
                c->local_first = c->local_count;
                c->current_file = declaration_file;
                place = check_type(c, parameters[p].type_node);
                c->current_file = call_file;
                c->local_first = saved_first;
            }
            Operand operand = check_expression(c, value, place);
            bool is_typeid = parameters[p].type_node != 0 && s->node_kinds[parameters[p].type_node] == NODE_TYPEID_TYPE;
            if (is_typeid) {
                if (operand.mode != MODE_TYPE) {
                    error_at(c, value, "this parameter takes a type");
                    ok = false;
                } else {
                    ok = bind_type(c, &bindings, value, name, operand.type);
                    if (ok && (s->node_b[parameters[p].type_node] & POLYMORPHIC_INTERFACE)) {
                        c->current_file = declaration_file;
                        ok = interface_match(c, &bindings, s->node_a[parameters[p].type_node], operand.type, value, true);
                        c->current_file = call_file;
                    }
                }
            } else if (operand.mode != MODE_CONSTANT) {
                error_at(c, value, "this parameter takes a constant");
                ok = false;
            } else if (bindings.count < BINDING_MOST) {
                c->current_file = declaration_file;
                u32 type = parameters[p].type_node != 0 ? check_type(c, parameters[p].type_node) : type_default(types, operand.type);
                c->current_file = call_file;
                convert_to(c, value, &operand, type, "the constant has the type");
                Binding *b = &bindings.items[bindings.count++];
                b->name = name;
                b->is_type = false;
                b->type = type;
                b->constant = operand.constant;
            }
        } else if (p == variadic) {
            // The elements check against the type of the instance, below.
        } else if (parameters[p].type_node != 0) {
            // A plain parameter type gives its type to the argument, so .Name
            // and {...} find theirs. It is checked in the file of the
            // declaration, with no local of the caller in scope.
            u32 place = TYPE_INVALID;
            Binding *already_bound = NULL;
            bool is_poly_param = s->node_kinds[parameters[p].type_node] == NODE_POLYMORPHIC_TYPE;
            if (is_poly_param) {
                already_bound = binding_find(&bindings, token_text(s, s->node_tokens[parameters[p].type_node]));
                if (already_bound != NULL && already_bound->is_type) place = already_bound->type;
            } else if (type_is_plain(s, procedure_node, parameters, parameter_count, parameters[p].type_node)) {
                u32 saved_first = c->local_first;
                c->local_first = c->local_count;
                c->current_file = declaration_file;
                place = check_type(c, parameters[p].type_node);
                c->current_file = call_file;
                c->local_first = saved_first;
            }
            bool has_later_same = false;
            if (is_poly_param) {
                Text pname = token_text(s, s->node_tokens[parameters[p].type_node]);
                for (u32 q = p + 1; q < parameter_count && !has_later_same; q++) {
                    if (given[q] != 0 && parameters[q].type_node != 0 && s->node_kinds[parameters[q].type_node] == NODE_POLYMORPHIC_TYPE &&
                        text_equal(token_text(s, s->node_tokens[parameters[q].type_node]), pname)) {
                        has_later_same = true;
                    }
                }
            }
            // If this argument needs a place type (.Name or {}) or is untyped and a later
            // parameter shares the same $T, defer to pass 2 so the concrete argument binds $T first.
            bool needs_place = is_poly_param && already_bound == NULL && has_later_same &&
                               (s->node_kinds[value] == NODE_IMPLICIT_SELECTOR || (s->node_kinds[value] == NODE_COMPOUND && s->node_a[value] == 0));
            if (needs_place) {
                deferred[p] = true;
            } else {
                Operand operand = check_expression(c, value, place);
                if (operand.mode == MODE_INVALID) ok = false;
                else if (is_poly_param && type_is_untyped(types, operand.type) && (already_bound != NULL || has_later_same)) {
                    deferred[p] = true;
                } else {
                    c->current_file = declaration_file;
                    ok = unify_pattern(c, &bindings, parameters[p].type_node, type_default(types, operand.type), value);
                    c->current_file = call_file;
                }
            }
        }
    }
    // Pass 2: resolve deferred untyped / place-dependent arguments against bindings from pass 1.
    for (u32 p = 0; p < parameter_count && ok; p++) {
        if (!deferred[p]) continue;
        u32 value = given[p];
        Binding *bound = binding_find(&bindings, token_text(s, s->node_tokens[parameters[p].type_node]));
        u32 place = bound != NULL && bound->is_type ? bound->type : TYPE_INVALID;
        Operand operand = check_expression(c, value, place);
        if (operand.mode == MODE_INVALID) ok = false;
        else if (bound != NULL && bound->is_type && type_is_untyped(types, operand.type)) {
            // Untyped constant converts to bound->type during argument checking below.
        } else {
            c->current_file = declaration_file;
            ok = unify_pattern(c, &bindings, parameters[p].type_node, type_default(types, operand.type), value);
            c->current_file = call_file;
        }
    }
    u32 procedure = ok ? instance_make(c, entity, &bindings, call_file) : NO_PROCEDURE;
    if (procedure != NO_PROCEDURE) {
        u32 type = program->procedure_types[procedure];
        // The call reaches its instance through the callee.
        program->node_constants[callee] = procedure + 1;
        program->node_types[callee] = type;
        // The arguments of the parameters of the instance take their types.
        u32 runtime = 0;
        u32 first = types->field_firsts[type];
        for (u32 p = 0; p < parameter_count; p++) {
            if (parameters[p].flags & FIELD_POLYMORPHIC_NAME) continue;
            if (p == variadic) {
                // Each positional argument from its place is an element; ..xs
                // passes a slice whole.
                u32 slice = types->field_types[first + runtime];
                for (u32 i = p; i < argument_count; i++) {
                    u32 argument = list_items(s, arguments)[i];
                    if (s->node_kinds[argument] == NODE_FIELD_VALUE) continue;
                    bool spread = s->node_kinds[argument] == NODE_UNARY && s->token_kinds[s->node_tokens[argument]] == TOKEN_ELLIPSIS;
                    if (spread) check_value_of_type(c, s->node_a[argument], slice, "the slice has the type");
                    else check_value_of_type(c, argument, types->elements[slice], "the element has the type");
                }
            } else if (given[p] != 0) {
                check_value_of_type(c, given[p], types->field_types[first + runtime], "the argument has the type");
            }
            runtime++;
        }
        u32 result_count = types->result_counts[type];
        if (result_count == 0) {
            result->mode = MODE_NO_VALUE;
            result->type = TYPE_VOID;
        } else if (result_count == 1) {
            result->mode = MODE_VALUE;
            result->type = types->field_types[first + types->field_counts[type]];
        } else {
            result->mode = MODE_VALUE;
            result->type = type_tuple(types, first + types->field_counts[type], result_count);
        }
    }
    return procedure;
}

u32 instantiate_record(Checker *c, u32 call, u32 entity) {
    Source *s = c->source;
    Types *types = c->types;
    Program *program = c->program;
    Entities *e = &program->entities;
    u32 struct_node = e->constants[entity];
    u32 parameter_list = record_field(s, s->node_a[struct_node], 1);
    Parameter parameters[64];
    u32 parameter_count = parameters_of(s, parameter_list, parameters, 64);
    u32 arguments = s->node_b[call];
    u32 result = TYPE_INVALID;
    Bindings bindings = {0};
    // A parameter with a default value may have no argument, as in Odin.
    u32 argument_count = list_count(s, arguments);
    u32 needed = 0;
    for (u32 p = 0; p < parameter_count; p++) {
        if (parameters[p].default_node == 0) needed = p + 1;
    }
    bool ok = argument_count >= needed && argument_count <= parameter_count;
    if (!ok) error_at(c, call, "the record takes one argument for each of its parameters with no default value");
    for (u32 p = 0; p < parameter_count && ok; p++) {
        bool given = p < argument_count;
        u32 value = given ? list_items(s, arguments)[p] : parameters[p].default_node;
        Text name = token_text(s, s->node_tokens[parameters[p].name]);
        // A default value names the declarations of the file of the record.
        u32 argument_file = c->current_file;
        if (!given) c->current_file = file_of_node(s, struct_node);
        u32 expected = TYPE_INVALID;
        if (parameters[p].type_node != 0 && s->node_kinds[parameters[p].type_node] != NODE_TYPEID_TYPE) {
            u32 type_file = c->current_file;
            c->current_file = file_of_node(s, struct_node);
            expected = check_type(c, parameters[p].type_node);
            c->current_file = type_file;
        }
        Operand operand = check_expression(c, value, expected);
        c->current_file = argument_file;
        bool is_typeid = parameters[p].type_node != 0 && s->node_kinds[parameters[p].type_node] == NODE_TYPEID_TYPE;
        if (is_typeid && operand.mode == MODE_TYPE) {
            ok = bind_type(c, &bindings, value, name, operand.type);
        } else if (!is_typeid && operand.mode == MODE_CONSTANT && bindings.count < BINDING_MOST) {
            // The type of the parameter names the imports of the file of the record.
            u32 call_file = c->current_file;
            c->current_file = file_of_node(s, struct_node);
            u32 type = parameters[p].type_node != 0 ? check_type(c, parameters[p].type_node) : type_default(types, operand.type);
            c->current_file = call_file;
            convert_to(c, value, &operand, type, "the constant has the type");
            Binding *b = &bindings.items[bindings.count++];
            b->name = name;
            b->is_type = false;
            b->type = type;
            b->constant = operand.constant;
        } else {
            error_at(c, value, is_typeid ? "this parameter takes a type" : "this parameter takes a constant");
            ok = false;
        }
    }
    if (ok) {
        u32 words[BINDING_MOST * 6];
        u32 word_count = key_of(c, &bindings, words);
        u32 found = instance_find(c, entity, words, word_count);
        if (found != NO_PROCEDURE) {
            result = found;
        } else if (c->instance_depth >= INSTANCE_DEPTH_MAX) {
            error_at(c, call, "polymorphic instantiation exceeds the maximum nesting depth");
        } else {
            Temp scratch = scratch_begin(&c->arena, 1);
            Saved_Scope saved = bindings_enter(c, &bindings, scratch.arena);
            // The fields name the declarations of the file of the record, not
            // those of the file of the instance.
            u32 call_file = c->current_file;
            c->current_file = file_of_node(s, struct_node);
            result = type_new(types, s->node_kinds[struct_node] == NODE_UNION_TYPE ? KIND_UNION : KIND_STRUCT);
            types->names[result] = e->names[entity];
            // The type exists before its fields, so a field can point to it.
            // A speculation made no type of the shared table: no instance names it.
            if (!c->speculative) instance_add(c, entity, words, word_count, result);
            check_record_instance(c, struct_node, result);
            if (s->prelude_module != 0 && s->file_modules[file_of_node(s, struct_node)] == s->prelude_module &&
                text_equal(e->names[entity], TEXT("Atomic")) && types->field_counts[result] == 1) {
                u32 inner = types->field_types[types->field_firsts[result]];
                Type_Kind ik = (Type_Kind)types->kinds[inner];
                u64 isize = types->sizes[inner];
                bool valid_atomic = (ik == KIND_INTEGER || ik == KIND_BOOLEAN || ik == KIND_ENUM || ik == KIND_POINTER ||
                                     ik == KIND_MULTI_POINTER || ik == KIND_RAWPTR || ik == KIND_BIT_SET) &&
                                    (isize == 1 || isize == 2 || isize == 4 || isize == 8);
                if (!valid_atomic) {
                    error_with_type(c, call, "Atomic(T) takes a 1, 2, 4 or 8 byte integer, boolean, enum, pointer or bit_set, not", inner);
                } else {
                    types->flags[result] |= TYPE_FLAG_ATOMIC;
                }
            }
            c->current_file = call_file;
            bindings_leave(c, saved);
            scratch_end(scratch);
        }
    }
    return result;
}
