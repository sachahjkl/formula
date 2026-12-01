// The typecheck of the expressions of memory: selectors of fields and of
// enumeration members, indexes, and compound literals.
#include "checker.h"

static Operand invalid_operand(void) {
    Operand result = {MODE_INVALID, TYPE_INVALID, 0};
    return result;
}

// The field of the name in a record or a union, or 0.
u32 field_find(Types *types, u32 type, Text name) {
    u32 result = 0;
    u32 first = types->field_firsts[type];
    for (u32 i = 0; i < types->field_counts[type] && result == 0; i++) {
        if (text_equal(types->field_names[first + i], name)) result = first + i;
    }
    return result;
}

Operand check_selector(Checker *c, u32 node) {
    Source *s = c->source;
    Types *types = c->types;
    Program *program = c->program;
    Text name = token_text(s, s->node_tokens[node]);
    Operand operand = check_expression(c, s->node_a[node], TYPE_INVALID);
    Operand result = invalid_operand();
    if (operand.mode == MODE_INVALID) {
        // A diagnostic exists.
    } else if (operand.mode == MODE_TYPE) {
        if (types->kinds[operand.type] != KIND_ENUM) {
            error_with_type(c, node, "a selector on a type names a member of an enumeration, and this type is", operand.type);
        } else {
            u32 field = field_find(types, operand.type, name);
            if (field == 0) {
                error_with_type(c, node, "the enumeration has no member of this name", operand.type);
            } else {
                result.mode = MODE_CONSTANT;
                result.type = operand.type;
                result.constant = constant_integer(c, types->field_values[field]);
            }
        }
    } else {
        u32 type = operand.type;
        Mode mode = operand.mode == MODE_VARIABLE ? MODE_VARIABLE : MODE_VALUE;
        // A selector through a pointer reads the record it points to.
        if (types->kinds[type] == KIND_POINTER) {
            type = types->elements[type];
            mode = MODE_VARIABLE;
        }
        Type_Kind kind = (Type_Kind)types->kinds[type];
        if (kind != KIND_STRUCT && kind != KIND_UNION) {
            error_with_type(c, node, "a selector takes a record, and this value is of the type", operand.type);
        } else {
            u32 field = kind == KIND_STRUCT ? field_find(types, type, name) : 0;
            if (field == 0) {
                error_with_type(c, node, "the record has no field of this name", type);
            } else {
                program->node_entities[node] = field;
                result.mode = mode;
                result.type = types->field_types[field];
            }
        }
    }
    record(c, node, result);
    return result;
}

Operand check_implicit_selector(Checker *c, u32 node, u32 expected) {
    Source *s = c->source;
    Types *types = c->types;
    Operand result = invalid_operand();
    if (expected == TYPE_INVALID || types->kinds[expected] != KIND_ENUM) {
        error_at(c, node, ".Name needs an enumeration type from its place");
    } else {
        u32 field = field_find(types, expected, token_text(s, s->node_tokens[node]));
        if (field == 0) {
            error_with_type(c, node, "the enumeration has no member of this name", expected);
        } else {
            result.mode = MODE_CONSTANT;
            result.type = expected;
            result.constant = constant_integer(c, types->field_values[field]);
        }
    }
    record(c, node, result);
    return result;
}

Operand check_index(Checker *c, u32 node) {
    Source *s = c->source;
    Types *types = c->types;
    Constants *k = &c->program->constants;
    Operand operand = check_expression(c, s->node_a[node], TYPE_INVALID);
    Operand result = invalid_operand();
    if (operand.mode != MODE_INVALID) {
        u32 type = operand.type;
        Mode mode = operand.mode == MODE_VARIABLE ? MODE_VARIABLE : MODE_VALUE;
        if (types->kinds[type] == KIND_POINTER && types->kinds[types->elements[type]] == KIND_ARRAY) {
            type = types->elements[type];
            mode = MODE_VARIABLE;
        }
        Type_Kind kind = (Type_Kind)types->kinds[type];
        u32 element = TYPE_INVALID;
        if (kind == KIND_ARRAY) {
            element = types->elements[type];
        } else if (kind == KIND_SLICE || kind == KIND_MULTI_POINTER) {
            element = types->elements[type];
            mode = MODE_VARIABLE;
        } else if (kind == KIND_STRING || kind == KIND_UNTYPED_STRING) {
            element = TYPE_U8;
            mode = MODE_VALUE;
        } else {
            error_with_type(c, node, "an index takes an array, a slice, a multi-pointer or a string, not", type);
        }
        u32 index_type = kind == KIND_ARRAY && types->bases[type] != 0 ? types->bases[type] : TYPE_INT;
        Operand index = check_expression(c, s->node_b[node], index_type);
        if (element != TYPE_INVALID && index.mode != MODE_INVALID) {
            if (types->kinds[index_type] == KIND_ENUM) {
                convert_to(c, s->node_b[node], &index, index_type, "the index has the type");
            } else if (!type_is_integer(types, index.type)) {
                error_with_type(c, s->node_b[node], "an index is an integer, not", index.type);
            } else if (type_is_untyped(types, index.type)) {
                convert_to(c, s->node_b[node], &index, TYPE_INT, "the index");
            }
            if (index.mode == MODE_CONSTANT && kind == KIND_ARRAY && types->bases[type] == 0) {
                Int128 v = k->integers[index.constant];
                if (int128_is_negative(v) || v.high != 0 || v.low >= types->counts[type]) error_at(c, s->node_b[node], "this index is past the end of the array");
            }
            result.mode = mode;
            result.type = element;
        }
    }
    record(c, node, result);
    return result;
}

Operand check_compound(Checker *c, u32 node, u32 expected) {
    Source *s = c->source;
    Types *types = c->types;
    Program *program = c->program;
    Constants *k = &program->constants;
    u32 elements = s->node_b[node];
    u32 count = list_count(s, elements);
    u32 *items = list_items(s, elements);
    u32 type_node = s->node_a[node];
    u32 type = expected;
    Operand result = invalid_operand();
    if (type_node != 0) {
        // [?]T takes its count from the elements.
        if (s->node_kinds[type_node] == NODE_ARRAY_TYPE && s->node_a[type_node] == 0) {
            u32 element = check_type(c, s->node_b[type_node]);
            type = element != TYPE_INVALID ? type_array(types, element, count, 0) : TYPE_INVALID;
            Operand made = {MODE_TYPE, type, 0};
            record(c, type_node, made);
        } else {
            type = check_type(c, type_node);
        }
    }
    bool ok = type != TYPE_INVALID;
    if (!ok && type_node == 0) error_at(c, node, "a compound literal needs a type, from itself or from its place");
    Type_Kind kind = ok ? (Type_Kind)types->kinds[type] : KIND_INVALID;
    if (ok && kind == KIND_STRUCT) {
        u32 first = types->field_firsts[type];
        u32 field_count = types->field_counts[type];
        bool named = count > 0 && s->node_kinds[items[0]] == NODE_FIELD_VALUE;
        if (!named && count > field_count) {
            error_at(c, node, "the record has fewer fields than this literal has values");
            ok = false;
        }
        for (u32 i = 0; i < count && ok; i++) {
            u32 item = items[i];
            bool is_named = s->node_kinds[item] == NODE_FIELD_VALUE;
            if (is_named != named) {
                error_at(c, item, "a literal gives all its values by name, or all by position");
                ok = false;
            } else if (is_named) {
                u32 name_node = s->node_a[item];
                u32 field = s->node_kinds[name_node] == NODE_NAME ? field_find(types, type, token_text(s, s->node_tokens[name_node])) : 0;
                if (field == 0) {
                    error_with_type(c, name_node, "the record has no field of this name", type);
                    ok = false;
                } else {
                    for (u32 j = 0; j < i; j++) {
                        if (program->node_entities[items[j]] == field) error_at(c, name_node, "this field has a value already");
                    }
                    program->node_entities[item] = field;
                    check_value_of_type(c, s->node_b[item], types->field_types[field], "the value has the type");
                }
            } else {
                check_value_of_type(c, item, types->field_types[first + i], "the value has the type");
            }
        }
    } else if (ok && kind == KIND_ARRAY) {
        u32 element = types->elements[type];
        u64 length = types->counts[type];
        u64 next = 0;
        for (u32 i = 0; i < count && ok; i++) {
            u32 item = items[i];
            u32 value = item;
            if (s->node_kinds[item] == NODE_FIELD_VALUE) {
                Operand index = check_expression(c, s->node_a[item], TYPE_INT);
                if (index.mode != MODE_CONSTANT || k->kinds[index.constant] != CONSTANT_INTEGER) {
                    error_at(c, s->node_a[item], "the index of an element is a constant integer");
                    ok = false;
                } else {
                    convert_to(c, s->node_a[item], &index, TYPE_INT, "the index");
                    next = k->integers[index.constant].low;
                }
                value = s->node_b[item];
            }
            if (ok && next >= length) {
                error_at(c, item, "this element is past the end of the array");
                ok = false;
            }
            if (ok) check_value_of_type(c, value, element, "the element has the type");
            next++;
        }
    } else if (ok) {
        error_with_type(c, node, "compound literals of this type come with a later layer of the compiler", type);
        ok = false;
    }
    if (ok) {
        result.mode = MODE_VALUE;
        result.type = type;
    }
    record(c, node, result);
    return result;
}

Operand check_slice(Checker *c, u32 node) {
    Source *s = c->source;
    Types *types = c->types;
    u32 fields = s->node_a[node];
    u32 operand_node = record_field(s, fields, 0);
    u32 low = record_field(s, fields, 1);
    u32 high = record_field(s, fields, 2);
    Operand operand = check_expression(c, operand_node, TYPE_INVALID);
    Operand result = invalid_operand();
    if (operand.mode != MODE_INVALID) {
        u32 type = operand.type;
        if (types->kinds[type] == KIND_POINTER && types->kinds[types->elements[type]] == KIND_ARRAY) type = types->elements[type];
        Type_Kind kind = (Type_Kind)types->kinds[type];
        if (type_is_untyped(types, operand.type)) {
            convert_to(c, operand_node, &operand, TYPE_STRING, "the value");
            type = TYPE_STRING;
            kind = KIND_STRING;
        }
        if (kind == KIND_ARRAY && operand.mode != MODE_VARIABLE && types->kinds[operand.type] != KIND_POINTER) {
            error_at(c, node, "a slice of an array takes an array with an address: a variable");
        } else if (kind == KIND_ARRAY || kind == KIND_SLICE || kind == KIND_MULTI_POINTER) {
            result.mode = MODE_VALUE;
            result.type = type_slice(types, types->elements[type]);
        } else if (kind == KIND_STRING) {
            result.mode = MODE_VALUE;
            result.type = TYPE_STRING;
        } else {
            error_with_type(c, node, "a slice takes an array, a slice, a string or a multi-pointer, not", operand.type);
        }
        if (kind == KIND_MULTI_POINTER && high == 0) error_at(c, node, "a slice of a multi-pointer needs its end");
        u32 ends[2] = {low, high};
        for (u32 i = 0; i < 2; i++) {
            if (ends[i] != 0) {
                Operand end = check_expression(c, ends[i], TYPE_INT);
                if (end.mode != MODE_INVALID && !type_is_integer(types, end.type)) error_with_type(c, ends[i], "an end of a slice is an integer, not", end.type);
                else if (end.mode != MODE_INVALID) convert_to(c, ends[i], &end, TYPE_INT, "the end of the slice");
            }
        }
    }
    record(c, node, result);
    return result;
}
