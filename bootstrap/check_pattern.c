// The typecheck of patterns (src/md/features/match.md): the cases of a
// switch with patterns, and x is P. A pattern is a tree of expression
// nodes. The check records on each node what it tests, for the lowering, and
// builds a tree of Pattern in scratch memory, for the completeness of the
// switch and the reach of each case: the usefulness of a row of a pattern
// matrix (Maranget, "Warnings for pattern matching", 2007).
#include "checker.h"

typedef enum Pattern_Kind {
    PATTERN_ANY = 0,     // _ or a binding: each value
    PATTERN_CONSTRUCTOR, // a variant, nil, a member, true, false, a record, an array
    PATTERN_VALUE,       // a constant or a range that is no constructor: it covers nothing
} Pattern_Kind;

typedef struct Pattern {
    Pattern_Kind kind;
    u32 type;        // the type of the place
    u32 constructor; // see constructor_count
    u32 count;
    struct Pattern **children;
    u32 node;
} Pattern;

#define PATTERN_BINDING_MOST 64

typedef struct Pattern_Binding {
    Text name;
    u32 node;      // the name node
    u32 type;
    bool reference;
    u32 entity;
} Pattern_Binding;

typedef struct Pattern_Check {
    Arena *arena;
    bool allow_bindings; // false in x is P
    bool addressable;    // the scrutinee has an address: &name binds into it
    Pattern_Binding bindings[PATTERN_BINDING_MOST];
    u32 binding_count;
} Pattern_Check;

// The constructors of a type, or 0 for a type whose values only _ and a
// binding cover. A union has nil (0, unless #no_nil) and each variant v
// (v + 1); an enumeration its members by index; a boolean false (0) and
// true (1); a record and a fixed array one constructor (0) with a child for
// each field or element.
static u32 constructor_count(Types *types, u32 type) {
    u32 result = 0;
    switch ((Type_Kind)types->kinds[type]) {
    case KIND_UNION: result = types->field_counts[type] + ((types->flags[type] & TYPE_FLAG_NO_NIL) ? 0 : 1); break;
    case KIND_ENUM: result = types->field_counts[type]; break;
    case KIND_BOOLEAN: result = 2; break;
    case KIND_STRUCT: result = (types->flags[type] & TYPE_FLAG_RAW_UNION) ? 0 : 1; break;
    case KIND_ARRAY: result = 1; break;
    default: break;
    }
    return result;
}

// The constructor at a position of the list of the type.
static u32 constructor_at(Types *types, u32 type, u32 position) {
    bool shifted = types->kinds[type] == KIND_UNION && (types->flags[type] & TYPE_FLAG_NO_NIL);
    return shifted ? position + 1 : position;
}

static u32 constructor_position(Types *types, u32 type, u32 constructor) {
    bool shifted = types->kinds[type] == KIND_UNION && (types->flags[type] & TYPE_FLAG_NO_NIL);
    return shifted ? constructor - 1 : constructor;
}

static u32 constructor_arity(Types *types, u32 type, u32 constructor) {
    u32 result = 0;
    switch ((Type_Kind)types->kinds[type]) {
    case KIND_UNION: result = constructor == 0 ? 0 : 1; break;
    case KIND_STRUCT: result = types->field_counts[type]; break;
    case KIND_ARRAY: result = (u32)types->counts[type]; break;
    default: break;
    }
    return result;
}

static u32 constructor_child_type(Types *types, u32 type, u32 constructor, u32 i) {
    u32 result = TYPE_INVALID;
    switch ((Type_Kind)types->kinds[type]) {
    case KIND_UNION: result = types->field_types[types->field_firsts[type] + constructor - 1]; break;
    case KIND_STRUCT: result = types->field_types[types->field_firsts[type] + i]; break;
    case KIND_ARRAY: result = types->elements[type]; break;
    default: break;
    }
    return result;
}

static Pattern *pattern_new(Arena *arena, Pattern_Kind kind, u32 type, u32 node) {
    Pattern *result = ARENA_PUSH_ARRAY(arena, Pattern, 1);
    result->kind = kind;
    result->type = type;
    result->node = node;
    return result;
}

// A constructor whose children are each _.
static Pattern *pattern_constructor(Arena *arena, Types *types, u32 type, u32 constructor, u32 node) {
    Pattern *result = pattern_new(arena, PATTERN_CONSTRUCTOR, type, node);
    result->constructor = constructor;
    result->count = constructor_arity(types, type, constructor);
    result->children = ARENA_PUSH_ARRAY(arena, Pattern *, result->count + 1);
    for (u32 i = 0; i < result->count; i++) result->children[i] = pattern_new(arena, PATTERN_ANY, constructor_child_type(types, type, constructor, i), node);
    return result;
}

// The rows whose first pattern is _, without it: the default matrix.
static u32 rows_default(Arena *arena, Pattern ***rows, u32 row_count, Pattern ****out) {
    Pattern ***result = ARENA_PUSH_ARRAY(arena, Pattern **, row_count + 1);
    u32 count = 0;
    for (u32 r = 0; r < row_count; r++) {
        if (rows[r][0]->kind == PATTERN_ANY) result[count++] = rows[r] + 1;
    }
    *out = result;
    return count;
}

static bool useful(Arena *arena, Types *types, Pattern ***rows, u32 row_count, Pattern **q, u32 width, Pattern **witness);

// Usefulness after the constructor of head in the first column: each row
// that starts with it or with _ gives its children (or _ for each), then its rest.
static bool useful_constructor(Arena *arena, Types *types, Pattern ***rows, u32 row_count, Pattern **q, u32 width, Pattern *head, Pattern **witness) {
    u32 type = head->type;
    u32 arity = head->count;
    u32 new_width = arity + width - 1;
    Pattern ***special = ARENA_PUSH_ARRAY(arena, Pattern **, row_count + 1);
    u32 special_count = 0;
    for (u32 r = 0; r < row_count; r++) {
        Pattern *first = rows[r][0];
        bool same = first->kind == PATTERN_CONSTRUCTOR && first->constructor == head->constructor;
        if (same || first->kind == PATTERN_ANY) {
            Pattern **row = ARENA_PUSH_ARRAY(arena, Pattern *, new_width + 1);
            for (u32 i = 0; i < arity; i++) {
                row[i] = same ? first->children[i] : pattern_new(arena, PATTERN_ANY, constructor_child_type(types, type, head->constructor, i), 0);
            }
            for (u32 i = 1; i < width; i++) row[arity + i - 1] = rows[r][i];
            special[special_count++] = row;
        }
    }
    Pattern **next = ARENA_PUSH_ARRAY(arena, Pattern *, new_width + 1);
    for (u32 i = 0; i < arity; i++) next[i] = head->children[i];
    for (u32 i = 1; i < width; i++) next[arity + i - 1] = q[i];
    Pattern **inner = witness != NULL ? ARENA_PUSH_ARRAY(arena, Pattern *, new_width + 1) : NULL;
    bool result = useful(arena, types, special, special_count, next, new_width, inner);
    if (result && witness != NULL) {
        Pattern *made = pattern_new(arena, PATTERN_CONSTRUCTOR, type, 0);
        made->constructor = head->constructor;
        made->count = arity;
        made->children = inner;
        witness[0] = made;
        for (u32 i = 1; i < width; i++) witness[i] = inner[arity + i - 1];
    }
    return result;
}

// Whether a value matches q and no row: q is useful. With a witness, the
// value, as a pattern for each column.
static bool useful(Arena *arena, Types *types, Pattern ***rows, u32 row_count, Pattern **q, u32 width, Pattern **witness) {
    bool result = false;
    if (width == 0) {
        result = row_count == 0;
    } else if (q[0]->kind == PATTERN_CONSTRUCTOR) {
        result = useful_constructor(arena, types, rows, row_count, q, width, q[0], witness);
    } else {
        u32 type = q[0]->type;
        u32 total = q[0]->kind == PATTERN_ANY ? constructor_count(types, type) : 0;
        bool *present = ARENA_PUSH_ARRAY(arena, bool, total + 1);
        for (u32 r = 0; r < row_count && total > 0; r++) {
            if (rows[r][0]->kind == PATTERN_CONSTRUCTOR) present[constructor_position(types, type, rows[r][0]->constructor)] = true;
        }
        bool complete = total > 0;
        u32 missing = total;
        for (u32 i = 0; i < total; i++) {
            if (!present[i]) {
                complete = false;
                if (missing == total) missing = i;
            }
        }
        if (complete) {
            // Each constructor appears: one of them must leave a value.
            for (u32 i = 0; i < total && !result; i++) {
                Pattern *head = pattern_constructor(arena, types, type, constructor_at(types, type, i), 0);
                result = useful_constructor(arena, types, rows, row_count, q, width, head, witness);
            }
        } else {
            // A constant, or a constructor that no row names: only the rows
            // that start with _ can cover it.
            Pattern ***rest;
            u32 rest_count = rows_default(arena, rows, row_count, &rest);
            result = useful(arena, types, rest, rest_count, q + 1, width - 1, witness != NULL ? witness + 1 : NULL);
            if (result && witness != NULL) {
                witness[0] = q[0];
                if (missing < total) witness[0] = pattern_constructor(arena, types, type, constructor_at(types, type, missing), 0);
            }
        }
    }
    return result;
}

// A pattern that each value of its place matches: _, or a record or an
// array whose parts are each trivial. It prints as _.
static bool pattern_trivial(Types *types, Pattern *p) {
    Type_Kind kind = (Type_Kind)types->kinds[p->type];
    bool result = p->kind == PATTERN_ANY;
    if (p->kind == PATTERN_CONSTRUCTOR && (kind == KIND_STRUCT || kind == KIND_ARRAY)) {
        result = true;
        for (u32 i = 0; i < p->count; i++) result = result && pattern_trivial(types, p->children[i]);
    }
    return result;
}

static void pattern_print(Types *types, Pattern *p, Output *out) {
    Type_Kind kind = (Type_Kind)types->kinds[p->type];
    if (p->kind != PATTERN_CONSTRUCTOR || pattern_trivial(types, p)) {
        output_c(out, "_");
    } else if (kind == KIND_UNION && p->constructor == 0) {
        output_c(out, "nil");
    } else if (kind == KIND_UNION) {
        Pattern *child = p->children[0];
        Type_Kind child_kind = (Type_Kind)types->kinds[child->type];
        if (pattern_trivial(types, child)) {
            type_print(types, child->type, out);
        } else if (child_kind == KIND_STRUCT || child_kind == KIND_ARRAY) {
            pattern_print(types, child, out);
        } else {
            type_print(types, child->type, out);
            output_c(out, "(");
            pattern_print(types, child, out);
            output_c(out, ")");
        }
    } else if (kind == KIND_ENUM) {
        output_c(out, ".");
        output_text(out, types->field_names[types->field_firsts[p->type] + p->constructor]);
    } else if (kind == KIND_BOOLEAN) {
        output_c(out, p->constructor != 0 ? "true" : "false");
    } else {
        type_print(types, p->type, out);
        output_c(out, "{");
        bool first = true;
        for (u32 i = 0; i < p->count; i++) {
            if (kind == KIND_STRUCT && pattern_trivial(types, p->children[i])) continue;
            if (!first) output_c(out, ", ");
            first = false;
            if (kind == KIND_STRUCT) {
                output_text(out, types->field_names[types->field_firsts[p->type] + i]);
                output_c(out, " = ");
            }
            pattern_print(types, p->children[i], out);
        }
        output_c(out, "}");
    }
}

static Pattern *check_pattern(Checker *c, Pattern_Check *pc, u32 node, u32 type);

// A name that binds the place: a copy, or with & a reference.
static Pattern *pattern_binding(Checker *c, Pattern_Check *pc, u32 name_node, u32 type, bool reference, u32 node) {
    Source *s = c->source;
    Text name = token_text(s, s->node_tokens[name_node]);
    if (!pc->allow_bindings) {
        error_at(c, node, "x is P binds no name: a name in P is a constant, and a switch binds names");
    } else if (reference && !pc->addressable) {
        error_at(c, node, "&name binds into the value of the switch, and this value has no address: switch on a variable");
    } else {
        bool twice = false;
        for (u32 i = 0; i < pc->binding_count; i++) twice = twice || text_equal(pc->bindings[i].name, name);
        if (twice) {
            error_at(c, name_node, "this pattern binds this name twice");
        } else if (pc->binding_count == PATTERN_BINDING_MOST) {
            error_at(c, name_node, "a case binds 64 names at most");
        } else {
            Pattern_Binding *b = &pc->bindings[pc->binding_count++];
            b->name = name;
            b->node = name_node;
            b->type = type;
            b->reference = reference;
            b->entity = 0;
        }
    }
    Operand operand = {MODE_VARIABLE, type, 0};
    record(c, name_node, operand);
    if (node != name_node) {
        Operand address = {MODE_VALUE, type, 0};
        record(c, node, address);
    }
    return pattern_new(pc->arena, PATTERN_ANY, type, node);
}

// A constant compared with ==: a constructor for a boolean or a member of
// an enumeration, else a value that covers nothing.
static Pattern *pattern_constant(Checker *c, Pattern_Check *pc, u32 node, u32 type) {
    Types *types = c->types;
    Program *program = c->program;
    Constants *k = &program->constants;
    Pattern *result = pattern_new(pc->arena, PATTERN_ANY, type, node);
    Type_Kind kind = (Type_Kind)types->kinds[type];
    if (kind == KIND_UNION) {
        error_at(c, node, "a pattern on a union is nil, a variant type, or a pattern of a variant");
    } else {
        Operand value = check_value_of_type(c, node, type, "the value of the case has the type");
        bool named_constant = node_names_entity(program, node) && program->entities.kinds[program->node_entities[node]] == ENTITY_CONSTANT;
        bool is_nil = node_names_entity(program, node) && program->entities.kinds[program->node_entities[node]] == ENTITY_NIL;
        bool comparable = kind == KIND_BOOLEAN || kind == KIND_INTEGER || kind == KIND_FLOAT || kind == KIND_ENUM || kind == KIND_BIT_SET ||
                          kind == KIND_STRING || kind == KIND_POINTER || kind == KIND_MULTI_POINTER || kind == KIND_RAWPTR ||
                          kind == KIND_PROCEDURE || kind == KIND_TYPEID || kind == KIND_STRUCT || kind == KIND_ARRAY;
        if (value.mode == MODE_INVALID) {
            // A diagnostic exists.
        } else if (value.mode != MODE_CONSTANT && !named_constant && !is_nil) {
            error_at(c, node, "a pattern compares constants; compare a variable in a guard");
        } else if (!comparable) {
            error_with_type(c, node, "a pattern compares no value of the type", type);
        } else if (value.mode == MODE_CONSTANT && kind == KIND_BOOLEAN) {
            result->kind = PATTERN_CONSTRUCTOR;
            result->constructor = k->integers[value.constant].low != 0 ? 1 : 0;
        } else if (value.mode == MODE_CONSTANT && kind == KIND_ENUM) {
            result->kind = PATTERN_VALUE;
            u32 first = types->field_firsts[type];
            for (u32 m = 0; m < types->field_counts[type] && result->kind == PATTERN_VALUE; m++) {
                if (int128_equal(types->field_values[first + m], k->integers[value.constant])) {
                    result->kind = PATTERN_CONSTRUCTOR;
                    result->constructor = m;
                }
            }
        } else {
            result->kind = PATTERN_VALUE;
        }
    }
    return result;
}

// The variant of the union that a type names, or TYPE_INVALID after a diagnostic.
static u32 pattern_variant(Checker *c, u32 node, u32 union_type, u32 variant) {
    Types *types = c->types;
    u32 result = TYPE_INVALID;
    for (u32 v = 0; v < types->field_counts[union_type]; v++) {
        if (types->field_types[types->field_firsts[union_type] + v] == variant) result = variant;
    }
    if (variant != TYPE_INVALID && result == TYPE_INVALID) error_with_type(c, node, "the union has no variant of this type", variant);
    return result;
}

static u32 variant_constructor(Types *types, u32 union_type, u32 variant) {
    u32 result = 0;
    for (u32 v = 0; v < types->field_counts[union_type]; v++) {
        if (types->field_types[types->field_firsts[union_type] + v] == variant) result = v + 1;
    }
    return result;
}

// T{f = p, ...} on a record, T{p, ...} on a fixed array: the place has the type T.
static Pattern *pattern_compound(Checker *c, Pattern_Check *pc, u32 node, u32 type) {
    Source *s = c->source;
    Types *types = c->types;
    Type_Kind kind = (Type_Kind)types->kinds[type];
    Pattern *result = pattern_new(pc->arena, PATTERN_ANY, type, node);
    u32 elements = s->node_b[node];
    u32 count = list_count(s, elements);
    if (kind == KIND_STRUCT && !(types->flags[type] & TYPE_FLAG_RAW_UNION)) {
        result = pattern_constructor(pc->arena, types, type, 0, node);
        bool *named = ARENA_PUSH_ARRAY(pc->arena, bool, result->count + 1);
        u32 first = types->field_firsts[type];
        for (u32 i = 0; i < count; i++) {
            u32 element = list_items(s, elements)[i];
            Node_Kind element_kind = (Node_Kind)s->node_kinds[element];
            u32 name_node = element_kind == NODE_FIELD_VALUE ? s->node_a[element] : element;
            if ((element_kind != NODE_FIELD_VALUE && element_kind != NODE_NAME) || s->node_kinds[name_node] != NODE_NAME) {
                error_at(c, element, "a record pattern names its fields: name = pattern, or a name that binds its field");
                continue;
            }
            Text name = token_text(s, s->node_tokens[name_node]);
            u32 field = types->field_counts[type];
            for (u32 f = 0; f < types->field_counts[type]; f++) {
                if (field == types->field_counts[type] && text_equal(types->field_names[first + f], name)) field = f;
            }
            if (field == types->field_counts[type]) {
                error_with_type(c, name_node, "this name is no field of the record", type);
                suggest_field(c, type, name);
            } else if (named[field]) {
                error_at(c, name_node, "the pattern names this field twice");
            } else {
                named[field] = true;
                u32 field_type = types->field_types[first + field];
                if (element_kind == NODE_NAME) {
                    // f alone is f = f: it binds the field to a local of its name.
                    result->children[field] = pattern_binding(c, pc, element, field_type, false, element);
                } else {
                    result->children[field] = check_pattern(c, pc, s->node_b[element], field_type);
                }
            }
        }
    } else if (kind == KIND_ARRAY) {
        result = pattern_constructor(pc->arena, types, type, 0, node);
        if (count != result->count) {
            error_with_type(c, node, "an array pattern gives a pattern for each element of", type);
        } else {
            for (u32 i = 0; i < count; i++) {
                u32 element = list_items(s, elements)[i];
                if (s->node_kinds[element] == NODE_FIELD_VALUE) error_at(c, element, "an array pattern gives its elements in order, with no names");
                else result->children[i] = check_pattern(c, pc, element, types->elements[type]);
            }
        }
    } else {
        error_with_type(c, node, "a pattern with braces takes a record or a fixed array, not", type);
    }
    return result;
}

// A variant pattern: the union holds the variant, and its value matches the
// child, or _ when there is none.
static Pattern *pattern_of_variant(Checker *c, Pattern_Check *pc, u32 node, u32 union_type, u32 variant, Pattern *child) {
    Pattern *result = pattern_new(pc->arena, PATTERN_ANY, union_type, node);
    if (variant != TYPE_INVALID) {
        result = pattern_constructor(pc->arena, c->types, union_type, variant_constructor(c->types, union_type, variant), node);
        if (child != NULL) result->children[0] = child;
    }
    Operand operand = {MODE_TYPE, variant, 0};
    record(c, node, operand);
    return result;
}

// The callee of T(p): a type with no parameters, not a call that makes a type.
static bool names_plain_type(Checker *c, u32 node) {
    Source *s = c->source;
    Entities *e = &c->program->entities;
    bool result = false;
    if (s->node_kinds[node] == NODE_NAME) {
        u32 found = scope_lookup(c, token_text(s, s->node_tokens[node]));
        result = found != 0 && e->kinds[found - 1] == ENTITY_TYPE && !(e->flags[found - 1] & ENTITY_POLYMORPHIC);
    }
    return result;
}

static bool type_node_kind(Node_Kind kind) {
    return kind == NODE_POINTER_TYPE || kind == NODE_MULTI_POINTER_TYPE || kind == NODE_ARRAY_TYPE || kind == NODE_SLICE_TYPE ||
           kind == NODE_PROCEDURE_TYPE || kind == NODE_SELECTOR || kind == NODE_CALL || kind == NODE_TYPEID_TYPE ||
           kind == NODE_BIT_SET_TYPE || kind == NODE_TAGGED;
}

// The pattern of the node against a place of the type.
static Pattern *check_pattern(Checker *c, Pattern_Check *pc, u32 node, u32 type) {
    Source *s = c->source;
    Types *types = c->types;
    Entities *e = &c->program->entities;
    Node_Kind kind = (Node_Kind)s->node_kinds[node];
    bool is_union = types->kinds[type] == KIND_UNION;
    Text name = kind == NODE_NAME ? token_text(s, s->node_tokens[node]) : (Text){NULL, 0};
    u32 found = kind == NODE_NAME ? scope_lookup(c, name) : 0;
    Pattern *result = NULL;
    if (type == TYPE_INVALID) {
        result = pattern_new(pc->arena, PATTERN_ANY, type, node);
    } else if (kind == NODE_NAME && text_equal(name, TEXT("_"))) {
        Operand operand = {MODE_NO_VALUE, type, 0};
        record(c, node, operand);
        result = pattern_new(pc->arena, PATTERN_ANY, type, node);
    } else if (kind == NODE_NAME && is_union && found != 0 && e->kinds[found - 1] == ENTITY_NIL) {
        if (types->flags[type] & TYPE_FLAG_NO_NIL) error_at(c, node, "this union is #no_nil: it never holds nil");
        Operand operand = {MODE_VALUE, TYPE_UNTYPED_NIL, 0};
        record(c, node, operand);
        result = pattern_new(pc->arena, PATTERN_CONSTRUCTOR, type, node);
        result->constructor = 0;
    } else if (kind == NODE_ADDRESS && s->node_kinds[s->node_a[node]] == NODE_NAME) {
        result = pattern_binding(c, pc, s->node_a[node], type, true, node);
    } else if (kind == NODE_NAME && found == 0) {
        result = pattern_binding(c, pc, node, type, false, node);
    } else if (kind == NODE_NAME && e->kinds[found - 1] == ENTITY_VARIABLE) {
        // A value that covers nothing: the cases after it say no more.
        error_at(c, node, "a pattern compares constants; compare a variable in a guard");
        result = pattern_new(pc->arena, PATTERN_VALUE, type, node);
    } else if (kind == NODE_NAME && e->kinds[found - 1] == ENTITY_TYPE) {
        u32 named = check_type(c, node);
        if (!is_union) {
            if (named != TYPE_INVALID) error_with_type(c, node, "a type is a pattern on a union only, and this place has the type", type);
            result = pattern_new(pc->arena, PATTERN_ANY, type, node);
        } else {
            result = pattern_of_variant(c, pc, node, type, pattern_variant(c, node, type, named), NULL);
        }
    } else if (kind == NODE_COMPOUND) {
        u32 type_node = s->node_a[node];
        u32 pattern_type = type_node != 0 ? check_type(c, type_node) : (is_union ? TYPE_INVALID : type);
        if (type_node == 0 && is_union) error_at(c, node, "a pattern with braces on a union names its variant: T{...}");
        if (pattern_type == TYPE_INVALID) {
            result = pattern_new(pc->arena, PATTERN_ANY, type, node);
        } else if (is_union) {
            u32 variant = pattern_variant(c, node, type, pattern_type);
            Pattern *child = variant != TYPE_INVALID ? pattern_compound(c, pc, node, variant) : NULL;
            result = pattern_of_variant(c, pc, node, type, variant, child);
        } else if (pattern_type != type) {
            error_with_type(c, node, "this pattern has another type than its place, which has the type", type);
            result = pattern_new(pc->arena, PATTERN_ANY, type, node);
        } else {
            result = pattern_compound(c, pc, node, type);
            Operand operand = {MODE_TYPE, type, 0};
            record(c, node, operand);
        }
    } else if (kind == NODE_CALL && is_union && names_plain_type(c, s->node_a[node])) {
        // T(p): the union holds T, and its value matches p.
        u32 arguments = s->node_b[node];
        u32 variant = pattern_variant(c, node, type, check_type(c, s->node_a[node]));
        Pattern *child = NULL;
        if (list_count(s, arguments) != 1 || s->node_kinds[list_items(s, arguments)[0]] == NODE_FIELD_VALUE) {
            error_at(c, node, "a variant pattern T(p) takes one pattern");
        } else if (variant != TYPE_INVALID) {
            child = check_pattern(c, pc, list_items(s, arguments)[0], variant);
        }
        result = pattern_of_variant(c, pc, node, type, variant, child);
    } else if (is_union && (type_node_kind(kind) || kind == NODE_NAME)) {
        u32 variant = check_type(c, node);
        result = pattern_of_variant(c, pc, node, type, pattern_variant(c, node, type, variant), NULL);
    } else if (kind == NODE_RANGE) {
        result = pattern_new(pc->arena, PATTERN_VALUE, type, node);
        Type_Kind type_kind = (Type_Kind)types->kinds[type];
        if (type_kind != KIND_INTEGER && type_kind != KIND_ENUM && type_kind != KIND_FLOAT) {
            error_with_type(c, node, "a range pattern takes an integer, a float or an enumeration, not", type);
        } else {
            Operand low = check_value_of_type(c, s->node_a[node], type, "the start of the range has the type");
            Operand high = check_value_of_type(c, s->node_b[node], type, "the end of the range has the type");
            if (low.mode != MODE_INVALID && high.mode != MODE_INVALID && (low.mode != MODE_CONSTANT || high.mode != MODE_CONSTANT)) {
                error_at(c, node, "a range of a case is two constants");
            }
            if (s->token_kinds[s->node_tokens[node]] == TOKEN_ELLIPSIS) error_at(c, node, "a range is a..<b or a..=b");
        }
        Operand range = {MODE_VALUE, type, 0};
        record(c, node, range);
    } else {
        result = pattern_constant(c, pc, node, type);
    }
    return result;
}

// Whether the label of a case uses a form that only a pattern has.
static bool label_is_pattern(Checker *c, u32 node, bool type_switch) {
    Source *s = c->source;
    Node_Kind kind = (Node_Kind)s->node_kinds[node];
    bool result = kind == NODE_COMPOUND || kind == NODE_ADDRESS;
    if (kind == NODE_NAME) {
        Text name = token_text(s, s->node_tokens[node]);
        result = text_equal(name, TEXT("_")) || scope_lookup(c, name) == 0;
    } else if (kind == NODE_CALL && type_switch) {
        result = names_plain_type(c, s->node_a[node]);
    }
    return result;
}

bool switch_has_patterns(Checker *c, u32 node, u32 tag_type, bool type_switch) {
    Source *s = c->source;
    Types *types = c->types;
    u32 clauses = record_field(s, s->node_a[node], 2);
    Type_Kind kind = (Type_Kind)types->kinds[tag_type];
    bool result = !type_switch && (kind == KIND_UNION || kind == KIND_STRUCT || kind == KIND_ARRAY);
    for (u32 i = 0; i < list_count(s, clauses) && !result; i++) {
        u32 label = s->node_a[list_items(s, clauses)[i]];
        u32 patterns = record_field(s, label, 0);
        result = record_field(s, label, 1) != 0;
        for (u32 j = 0; j < list_count(s, patterns) && !result; j++) result = label_is_pattern(c, list_items(s, patterns)[j], type_switch);
    }
    return result;
}

// A name among the nodes of a case after its binding names the entity: the
// case uses it. The binding names of each alternative do not count.
static bool binding_used(Checker *c, u32 entity, u32 from, u32 clause, const u32 *binding_nodes, u32 binding_node_count) {
    Source *s = c->source;
    bool result = false;
    for (u32 n = from; n < clause && !result; n++) {
        if (s->node_kinds[n] == NODE_NAME && c->program->node_entities[n] == entity) {
            bool binds = false;
            for (u32 i = 0; i < binding_node_count; i++) binds = binds || binding_nodes[i] == n;
            result = !binds;
        }
    }
    return result;
}

static void error_unreachable(Checker *c, u32 node, u32 covering_case) {
    Source *s = c->source;
    // T{...} is placed at its type, not at its brace.
    u32 at = s->node_kinds[node] == NODE_COMPOUND && s->node_a[node] != 0 ? s->node_a[node] : node;
    error_at(c, at, "this case is never reached: the cases above match each value that it matches");
    if (covering_case != 0) {
        u32 file;
        u32 line;
        u32 column;
        source_place(s, s->token_starts[s->node_tokens[covering_case]], &file, &line, &column);
        output_c(c->diagnostics, "    note: the case at line ");
        output_u64(c->diagnostics, line);
        output_c(c->diagnostics, " matches each of its values\n");
    }
}

void check_switch_patterns(Checker *c, u32 node, u32 type, bool addressable, u32 switch_name, u32 flags) {
    Source *s = c->source;
    Types *types = c->types;
    Program *program = c->program;
    u32 clauses = record_field(s, s->node_a[node], 2);
    u32 clause_count = list_count(s, clauses);
    Temp scratch = scratch_begin(&c->arena, 1);
    Arena *arena = scratch.arena;
    u32 row_capacity = 0;
    for (u32 i = 0; i < clause_count; i++) row_capacity += list_count(s, record_field(s, s->node_a[list_items(s, clauses)[i]], 0));
    Pattern ***rows = ARENA_PUSH_ARRAY(arena, Pattern **, row_capacity + 1);
    u32 *row_cases = ARENA_PUSH_ARRAY(arena, u32, row_capacity + 1);
    u32 row_count = 0;
    bool *binds = ARENA_PUSH_ARRAY(arena, bool, clause_count + 1);
    u32 defaults = 0;
    // What the lowering reads the value with: a reference needs its address (1), a guard a copy (2).
    u32 needs = 0;
    for (u32 i = 0; i < clause_count; i++) {
        u32 clause = list_items(s, clauses)[i];
        u32 patterns = record_field(s, s->node_a[clause], 0);
        u32 guard = record_field(s, s->node_a[clause], 1);
        u32 statements = s->node_b[clause];
        u32 count = list_count(s, patterns);
        if (count == 0) {
            defaults++;
            if (defaults == 2) error_at(c, clause, "a switch has one default case");
        }
        u32 clause_mark = c->local_count;
        scope_open(c);
        Pattern_Check *first = ARENA_PUSH_ARRAY(arena, Pattern_Check, 1);
        first->arena = arena;
        first->allow_bindings = true;
        first->addressable = addressable;
        Pattern **alternatives = ARENA_PUSH_ARRAY(arena, Pattern *, count + 1);
        // The name nodes of the bindings of each alternative, with the index of their binding in the first.
        u32 *binding_nodes = ARENA_PUSH_ARRAY(arena, u32, count * PATTERN_BINDING_MOST + 1);
        u32 *binding_of_node = ARENA_PUSH_ARRAY(arena, u32, count * PATTERN_BINDING_MOST + 1);
        u32 binding_node_count = 0;
        for (u32 j = 0; j < count; j++) {
            u32 pattern = list_items(s, patterns)[j];
            if (j == 0) {
                alternatives[j] = check_pattern(c, first, pattern, type);
                for (u32 b = 0; b < first->binding_count; b++) {
                    binding_of_node[binding_node_count] = b;
                    binding_nodes[binding_node_count++] = first->bindings[b].node;
                }
            } else {
                Pattern_Check *other = ARENA_PUSH_ARRAY(arena, Pattern_Check, 1);
                other->arena = arena;
                other->allow_bindings = true;
                other->addressable = addressable;
                alternatives[j] = check_pattern(c, other, pattern, type);
                bool same = other->binding_count == first->binding_count;
                for (u32 b = 0; b < other->binding_count; b++) {
                    u32 match = first->binding_count;
                    for (u32 a = 0; a < first->binding_count; a++) {
                        if (text_equal(first->bindings[a].name, other->bindings[b].name)) match = a;
                    }
                    if (match == first->binding_count || first->bindings[match].type != other->bindings[b].type ||
                        first->bindings[match].reference != other->bindings[b].reference) {
                        same = false;
                    } else {
                        binding_of_node[binding_node_count] = match;
                        binding_nodes[binding_node_count++] = other->bindings[b].node;
                    }
                }
                if (!same) error_at(c, pattern, "the alternatives of a case bind the same names, with the same types and the same &");
            }
        }
        binds[i] = first->binding_count > 0;
        for (u32 b = 0; b < first->binding_count; b++) {
            Pattern_Binding *binding = &first->bindings[b];
            binding->entity = local_variable(c, binding->name, binding->node, binding->type);
            // A copy takes no value, as the name of switch v in u; a reference writes into the value of the switch.
            if (!binding->reference) program->entities.flags[binding->entity] |= ENTITY_READ_ONLY;
            if (binding->reference) needs |= 1;
            scope_declare_local(c, binding->entity, binding->node);
        }
        for (u32 n = 0; n < binding_node_count; n++) program->node_entities[binding_nodes[n]] = first->bindings[binding_of_node[n]].entity;
        if (switch_name != 0) {
            // The name of switch v in u: the variant in a case of one variant, else the union.
            u32 value_type = type;
            if (count == 1 && alternatives[0]->kind == PATTERN_CONSTRUCTOR && alternatives[0]->constructor != 0) {
                value_type = constructor_child_type(types, type, alternatives[0]->constructor, 0);
            }
            u32 entity = local_variable(c, token_text(s, s->node_tokens[switch_name]), switch_name, value_type);
            if (!(flags & SWITCH_REFERENCE)) program->entities.flags[entity] |= ENTITY_READ_ONLY;
            program->node_entities[clause] = entity;
            scope_declare_local(c, entity, switch_name);
        }
        if (guard != 0) {
            check_value_of_type(c, guard, TYPE_BOOL, "the guard has the type");
            needs |= 2;
        }
        for (u32 j = 0; j < list_count(s, statements); j++) {
            u32 statement = list_items(s, statements)[j];
            bool is_fallthrough = s->node_kinds[statement] == NODE_BRANCH && s->token_kinds[s->node_tokens[statement]] == TOKEN_FALLTHROUGH;
            if (is_fallthrough && (j + 1 != list_count(s, statements) || i + 1 == clause_count)) {
                error_at(c, statement, "fallthrough ends a case that another case follows");
            }
            check_statement(c, statement);
        }
        // A misspelled constant binds a name that matches each value: the
        // unused binding tells it.
        for (u32 b = 0; b < first->binding_count; b++) {
            Pattern_Binding *binding = &first->bindings[b];
            if (!binding_used(c, binding->entity, binding->node + 1, clause, binding_nodes, binding_node_count)) {
                error_at(c, binding->node, "the case does not use this binding: a misspelled constant binds a name");
                suggest_name(c, binding->name);
            }
        }
        scope_close(c, clause_mark);
        for (u32 j = 0; j < count; j++) {
            Pattern **q = &alternatives[j];
            if (!useful(arena, types, rows, row_count, q, 1, NULL)) {
                u32 covering = 0;
                for (u32 r = 0; r < row_count && covering == 0; r++) {
                    if (!useful(arena, types, &rows[r], 1, q, 1, NULL)) covering = row_cases[r];
                }
                error_unreachable(c, list_items(s, patterns)[j], covering);
            }
        }
        // A guarded case covers nothing: the check does not reason on conditions.
        for (u32 j = 0; j < count && guard == 0; j++) {
            row_cases[row_count] = clause;
            rows[row_count++] = &alternatives[j];
        }
    }
    for (u32 i = 0; i + 1 < clause_count; i++) {
        u32 statements = s->node_b[list_items(s, clauses)[i]];
        u32 last = list_count(s, statements) > 0 ? list_items(s, statements)[list_count(s, statements) - 1] : 0;
        bool falls = last != 0 && s->node_kinds[last] == NODE_BRANCH && s->token_kinds[s->node_tokens[last]] == TOKEN_FALLTHROUGH;
        if (falls && binds[i + 1]) error_at(c, last, "fallthrough goes into a case with bindings, whose values do not exist on that path");
    }
    if (!(flags & SWITCH_PARTIAL) && defaults == 0 && constructor_count(types, type) > 0) {
        Pattern *any = pattern_new(arena, PATTERN_ANY, type, 0);
        Pattern *witness = NULL;
        if (useful(arena, types, rows, row_count, &any, 1, &witness)) {
            error_at(c, node, "the switch does not handle each value: add a case, a default case, or #partial");
            output_c(c->diagnostics, "    note: no case handles \x60");
            pattern_print(types, witness, c->diagnostics);
            output_c(c->diagnostics, "\x60\n");
        }
    }
    // The switch node tells its lowering: a switch with patterns, the type of
    // its value, and what it needs.
    Operand mark = {MODE_VALUE, type, needs};
    record(c, node, mark);
    scratch_end(scratch);
}

Operand check_is(Checker *c, u32 node) {
    Source *s = c->source;
    Types *types = c->types;
    Operand result = {MODE_INVALID, TYPE_INVALID, 0};
    u32 value_node = s->node_a[node];
    Operand value = check_expression(c, value_node, TYPE_INVALID);
    if (value.mode == MODE_TYPE) {
        error_at(c, value_node, "x is P takes a value on its left, not a type");
    } else if (value.mode != MODE_INVALID) {
        u32 type = type_default(types, value.type);
        if (type == TYPE_UNTYPED_NIL) {
            error_at(c, value_node, "nil has no type: x is P takes a value of a type");
        } else if (convert_to(c, value_node, &value, type, "the value")) {
            Temp scratch = scratch_begin(&c->arena, 1);
            Pattern_Check *pc = ARENA_PUSH_ARRAY(scratch.arena, Pattern_Check, 1);
            pc->arena = scratch.arena;
            check_pattern(c, pc, s->node_b[node], type);
            scratch_end(scratch);
            result.mode = MODE_VALUE;
            result.type = TYPE_UNTYPED_BOOLEAN;
        }
    }
    record(c, node, result);
    return result;
}
