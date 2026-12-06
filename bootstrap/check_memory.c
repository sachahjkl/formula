// The typecheck of the expressions of memory: selectors of fields and of
// enumeration members, indexes, and compound literals.
#include "checker.h"

// A pointer to an array, a #soa, a slice or a string: an index, a slice and
// len reach through it, as in Odin.
bool pointer_reaches_sequence(Types *types, u32 pointer) {
    Type_Kind kind = (Type_Kind)types->kinds[types->elements[pointer]];
    return kind == KIND_ARRAY || kind == KIND_SOA || kind == KIND_SLICE || kind == KIND_STRING;
}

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

static u32 field_using_path_rec(
    Types *types, u32 type, Text name, bool allow_pointer,
    u64 accum_offset,
    u64 *deref_offsets, u32 *deref_count, u32 max_derefs,
    u64 *final_offset,
    u32 *visited, u32 visited_count
) {
    u32 result = 0;
    u32 first = types->field_firsts[type];
    u32 count = types->field_counts[type];
    for (u32 i = 0; i < count && result == 0; i++) {
        if (text_equal(types->field_names[first + i], name)) {
            *final_offset = accum_offset + types->field_offsets[first + i];
            result = first + i;
        }
    }
    bool cycle = false;
    for (u32 v = 0; v < visited_count && !cycle; v++) {
        if (visited[v] == type) cycle = true;
    }
    if (result == 0 && !cycle && visited_count < 32) {
        visited[visited_count] = type;
        for (u32 i = 0; i < count && result == 0; i++) {
            u32 holder = first + i;
            if ((types->field_flags[holder] & FIELD_USING) == 0) continue;
            u32 holder_type = types->field_types[holder];
            u64 holder_off = accum_offset + types->field_offsets[holder];
            if (types->kinds[holder_type] == KIND_STRUCT) {
                u32 saved_derefs = *deref_count;
                u32 found = field_using_path_rec(
                    types, holder_type, name, allow_pointer,
                    holder_off,
                    deref_offsets, deref_count, max_derefs,
                    final_offset,
                    visited, visited_count + 1
                );
                if (found != 0) result = found;
                else *deref_count = saved_derefs;
            } else if (allow_pointer && types->kinds[holder_type] == KIND_POINTER &&
                       types->kinds[types->elements[holder_type]] == KIND_STRUCT &&
                       *deref_count < max_derefs) {
                u32 saved_derefs = *deref_count;
                deref_offsets[*deref_count] = holder_off;
                (*deref_count)++;
                u32 found = field_using_path_rec(
                    types, types->elements[holder_type], name, allow_pointer,
                    0,
                    deref_offsets, deref_count, max_derefs,
                    final_offset,
                    visited, visited_count + 1
                );
                if (found != 0) result = found;
                else *deref_count = saved_derefs;
            }
        }
    }
    return result;
}

u32 field_using_path(Types *types, u32 type, Text name, bool allow_pointer, u64 *deref_offsets, u32 *deref_count, u32 max_derefs, u64 *final_offset) {
    u32 visited[32];
    *deref_count = 0;
    *final_offset = 0;
    u32 result = 0;
    if (types->kinds[type] == KIND_STRUCT) {
        result = field_using_path_rec(types, type, name, allow_pointer, 0, deref_offsets, deref_count, max_derefs, final_offset, visited, 0);
    }
    return result;
}

static bool type_struct_has_using_base_rec(Types *types, u32 sub_struct, u32 base_struct, u32 *visited, u32 visited_count) {
    bool result = false;
    bool cycle = false;
    for (u32 v = 0; v < visited_count && !cycle; v++) {
        if (visited[v] == sub_struct) cycle = true;
    }
    if (!cycle && visited_count < 32 && types->kinds[sub_struct] == KIND_STRUCT) {
        visited[visited_count] = sub_struct;
        u32 first = types->field_firsts[sub_struct];
        u32 count = types->field_counts[sub_struct];
        for (u32 i = 0; i < count && !result; i++) {
            u32 holder = first + i;
            if ((types->field_flags[holder] & FIELD_USING) == 0 || types->field_offsets[holder] != 0) continue;
            u32 holder_type = types->field_types[holder];
            if (holder_type == base_struct) {
                result = true;
            } else if (types->kinds[holder_type] == KIND_STRUCT) {
                result = type_struct_has_using_base_rec(types, holder_type, base_struct, visited, visited_count + 1);
            }
        }
    }
    return result;
}

bool type_struct_has_using_base(Types *types, u32 sub_struct, u32 base_struct) {
    u32 visited[32];
    bool result = false;
    if (sub_struct != TYPE_INVALID && base_struct != TYPE_INVALID && types->kinds[sub_struct] == KIND_STRUCT && types->kinds[base_struct] == KIND_STRUCT) {
        result = type_struct_has_using_base_rec(types, sub_struct, base_struct, visited, 0);
    }
    return result;
}

// A field of a record directly or through any depth of using fields, or 0.
u32 field_find_reachable(Types *types, u32 type, Text name) {
    u64 derefs[16];
    u32 deref_count = 0;
    u64 final_off = 0;
    u32 result = field_using_path(types, type, name, true, derefs, &deref_count, 16, &final_off);
    return result;
}

// module.name: a declaration of an imported source module.
static Operand check_imported(Checker *c, u32 node, u32 import_entity) {
    Source *s = c->source;
    Program *program = c->program;
    program->node_entities[s->node_a[node]] = import_entity;
    u32 module = program->entities.procedures[import_entity];
    u32 member = module_lookup(c, module, token_text(s, s->node_tokens[node]));
    Operand result = invalid_operand();
    if (member != 0 && (program->entities.flags[member - 1] & (ENTITY_PRIVATE | ENTITY_FILE_PRIVATE))) {
        error_at(c, node, "this declaration is private to its source module");
        record(c, node, result);
    } else if (member == 0) {
        error_at(c, node, "the imported source module has no declaration of this name");
        record(c, node, result);
    } else {
        result = operand_of_entity(c, node, member - 1);
    }
    return result;
}

static Operand check_value_selector(Checker *c, u32 node);

Operand check_selector(Checker *c, u32 node) {
    Source *s = c->source;
    u32 operand_node = s->node_a[node];
    u32 imported = 0;
    if (s->node_kinds[operand_node] == NODE_NAME) {
        u32 found = scope_lookup(c, token_text(s, s->node_tokens[operand_node]));
        if (found != 0 && c->program->entities.kinds[found - 1] == ENTITY_MODULE) imported = found;
    }
    Operand result = imported != 0 ? check_imported(c, node, imported - 1) : check_value_selector(c, node);
    return result;
}

// The constant of a field of a constant record, + 1, or 0: the record is
// named by a constant declaration whose value is a literal, and the field
// is a number, a boolean or a member in it, or missing (zero).
static u32 constant_field(Checker *c, u32 operand_node, u32 type, u32 field) {
    Source *s = c->source;
    Program *program = c->program;
    Types *types = c->types;
    Entities *e = &program->entities;
    u32 result = 0;
    u32 entity = node_names_entity(program, operand_node) ? program->node_entities[operand_node] : 0xFFFFFFFFu;
    u32 field_type = types->field_types[field];
    Type_Kind field_kind = (Type_Kind)types->kinds[field_type];
    bool scalar = type_is_integer(types, field_type) || type_is_float(types, field_type) || type_is_boolean(types, field_type) || field_kind == KIND_ENUM;
    if (scalar && entity != 0xFFFFFFFFu && e->kinds[entity] == ENTITY_CONSTANT && e->constants[entity] == 0 && e->nodes[entity] != 0 &&
        s->node_kinds[e->nodes[entity]] == NODE_DECLARATION) {
        u32 values = record_field(s, s->node_a[e->nodes[entity]], 3);
        u32 value = e->value_indexes[entity] < list_count(s, values) ? list_items(s, values)[e->value_indexes[entity]] : 0;
        if (value != 0 && s->node_kinds[value] == NODE_COMPOUND) {
            u32 elements = s->node_b[value];
            u32 found = 0;
            bool missing = true;
            for (u32 i = 0; i < list_count(s, elements); i++) {
                u32 item = list_items(s, elements)[i];
                bool named = s->node_kinds[item] == NODE_FIELD_VALUE;
                bool here = named ? program->node_entities[item] == field : types->field_firsts[type] + i == field;
                if (here) {
                    missing = false;
                    found = named ? s->node_b[item] : item;
                }
            }
            if (found != 0 && program->node_modes[found] == MODE_CONSTANT) result = program->node_constants[found] + 1;
            else if (missing && !type_is_float(types, field_type)) result = constant_integer(c, int128_from_u64(0)) + 1;
        }
    }
    return result;
}

static Operand check_value_selector(Checker *c, u32 node) {
    Source *s = c->source;
    Types *types = c->types;
    Program *program = c->program;
    Text name = token_text(s, s->node_tokens[node]);
    u32 operand_node = s->node_a[node];
    Operand operand = check_expression(c, operand_node, TYPE_INVALID);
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
                result.type = (operand.type == c->current_enum_type && c->current_enum_type != TYPE_INVALID) ? types->bases[c->current_enum_type] : operand.type;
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
        // A swizzle of an array of 1 to 4 elements: a.x, a.zyx, a.rgba.
        u32 swizzle = 0;
        u32 swizzle_count = 0;
        if ((kind == KIND_ARRAY || kind == KIND_SIMD) && types->counts[type] <= 4 && types->bases[type] == 0 && name.count >= 1 && name.count <= 4) {
            bool valid = true;
            for (u64 i = 0; i < name.count && valid; i++) {
                u8 letter = name.bytes[i];
                u32 lane = letter == 'x' || letter == 'r' ? 0 : letter == 'y' || letter == 'g' ? 1 : letter == 'z' || letter == 'b' ? 2 : letter == 'w' || letter == 'a' ? 3 : 4;
                if (lane >= types->counts[type]) valid = false;
                swizzle |= lane << (2 * i);
            }
            if (valid) swizzle_count = (u32)name.count;
        }
        if (swizzle_count > 0) {
            // node_entities 0 marks a swizzle; node_constants holds its count and its lanes.
            u32 element = types->elements[type];
            program->node_entities[node] = 0;
            result.mode = swizzle_count == 1 ? mode : MODE_VALUE;
            result.type = swizzle_count == 1 ? element : (kind == KIND_SIMD ? type_simd(types, element, swizzle_count) : type_array(types, element, swizzle_count, 0));
            result.constant = swizzle_count | (swizzle << 4);
        } else if (kind == KIND_BIT_SET && (text_equal(name, TEXT("first")) || text_equal(name, TEXT("last")))) {
            bool is_first = text_equal(name, TEXT("first"));
            u32 element = types->elements[type];
            if (operand.mode == MODE_CONSTANT && program->constants.kinds[operand.constant] == CONSTANT_INTEGER) {
                Int128 bits = program->constants.integers[operand.constant];
                if (bits.low == 0 && bits.high == 0) {
                    error_at(c, node, "this bit set is empty: it has no first or last element");
                } else {
                    u64 pos = 0;
                    if (is_first) {
                        u64 w = bits.low != 0 ? bits.low : bits.high;
                        u64 base_bit = bits.low != 0 ? 0 : 64;
                        while (((w >> pos) & 1) == 0) pos++;
                        pos += base_bit;
                    } else {
                        u64 w = bits.high != 0 ? bits.high : bits.low;
                        u64 base_bit = bits.high != 0 ? 64 : 0;
                        pos = 63;
                        while (pos > 0 && ((w >> pos) & 1) == 0) pos--;
                        pos += base_bit;
                    }
                    result.mode = MODE_CONSTANT;
                    result.type = element;
                    result.constant = constant_integer(c, int128_from_u64(types->counts[type] + pos));
                }
            } else {
                result.mode = MODE_VALUE;
                result.type = element;
            }
        } else if (kind == KIND_STRUCT && (types->flags[type] & TYPE_FLAG_ATOMIC) != 0) {
            Builtin atomic_method = BUILTIN_NONE;
            if (text_equal(name, TEXT("load"))) atomic_method = BUILTIN_ATOMIC_LOAD;
            else if (text_equal(name, TEXT("store"))) atomic_method = BUILTIN_ATOMIC_STORE;
            else if (text_equal(name, TEXT("add"))) atomic_method = BUILTIN_ATOMIC_ADD;
            else if (text_equal(name, TEXT("sub"))) atomic_method = BUILTIN_ATOMIC_SUBTRACT;
            else if (text_equal(name, TEXT("and"))) atomic_method = BUILTIN_ATOMIC_AND;
            else if (text_equal(name, TEXT("or"))) atomic_method = BUILTIN_ATOMIC_OR;
            else if (text_equal(name, TEXT("xor"))) atomic_method = BUILTIN_ATOMIC_XOR;
            else if (text_equal(name, TEXT("nand"))) atomic_method = BUILTIN_ATOMIC_NAND;
            else if (text_equal(name, TEXT("exchange"))) atomic_method = BUILTIN_ATOMIC_EXCHANGE;
            else if (text_equal(name, TEXT("compare_exchange"))) atomic_method = BUILTIN_ATOMIC_CAS;
            if (atomic_method != BUILTIN_NONE) {
                if (mode != MODE_VARIABLE) {
                    error_at(c, operand_node, "an atomic operation requires an addressable Atomic(T) variable or pointer");
                } else {
                    program->node_entities[node] = 0;
                    result.mode = MODE_BUILTIN;
                    result.type = types->field_types[types->field_firsts[type]];
                    result.constant = (u32)atomic_method;
                }
            } else {
                error_at(c, node, "an Atomic(T) value has no plain field access: use .load(), .store(), .add(), .sub(), .and(), .or(), .xor(), .exchange(), .compare_exchange() or op=");
            }
        } else if (kind != KIND_STRUCT && kind != KIND_UNION && kind != KIND_ANY) {
            error_with_type(c, node, "a selector takes a record, and this value is of the type", operand.type);
        } else {
            u32 field = (kind == KIND_STRUCT || kind == KIND_ANY) ? field_find(types, type, name) : 0;
            u64 extra = 0;
            u32 deref_count = 0;
            if (field == 0 && kind == KIND_STRUCT) {
                u64 derefs[16];
                u64 final_off = 0;
                field = field_using_path(types, type, name, true, derefs, &deref_count, 16, &final_off);
                if (field != 0 && deref_count == 0) extra = final_off - types->field_offsets[field];
            }
            if (field == 0) {
                error_with_type(c, node, "the record has no field of this name", type);
                suggest_field(c, type, name);
            } else {
                program->node_entities[node] = field;
                // The offset of the record of a field reached through value using,
                // or 0x80000000u when the using chain traverses a pointer-to-struct.
                result.constant = deref_count > 0 ? 0x80000000u : (u32)extra;
                result.mode = deref_count > 0 ? MODE_VARIABLE : mode;
                result.type = types->field_types[field];
                // A field of a constant record whose value is a constant is
                // a constant too, as WHOLE.pages / 2 in another constant.
                u32 known = deref_count == 0 && extra == 0 && kind == KIND_STRUCT ? constant_field(c, operand_node, type, field) : 0;
                if (known != 0) {
                    result.mode = MODE_CONSTANT;
                    result.constant = known - 1;
                }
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
    if (expected != TYPE_INVALID && types->kinds[expected] == KIND_UNION) {
        // A union with one enumeration among its variants, as Maybe(E): .Name
        // is a member of it, as in Odin.
        u32 found = TYPE_INVALID;
        u32 count = 0;
        for (u32 v = 0; v < types->field_counts[expected]; v++) {
            u32 variant = types->field_types[types->field_firsts[expected] + v];
            if (types->kinds[variant] == KIND_ENUM) {
                found = variant;
                count++;
            }
        }
        if (count == 1) expected = found;
    }
    if ((expected == TYPE_INVALID || types->kinds[expected] != KIND_ENUM) && c->current_enum_type != TYPE_INVALID) {
        expected = c->current_enum_type;
    }
    if (expected == TYPE_INVALID || types->kinds[expected] != KIND_ENUM) {
        error_at(c, node, ".Name needs an enumeration type from its place");
    } else {
        u32 field = field_find(types, expected, token_text(s, s->node_tokens[node]));
        if (field == 0) {
            error_with_type(c, node, "the enumeration has no member of this name", expected);
        } else {
            result.mode = MODE_CONSTANT;
            result.type = (expected == c->current_enum_type && c->current_enum_type != TYPE_INVALID) ? types->bases[c->current_enum_type] : expected;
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
        if (types->kinds[type] == KIND_POINTER && pointer_reaches_sequence(types, type)) {
            type = types->elements[type];
            mode = types->kinds[type] == KIND_STRING ? MODE_VALUE : MODE_VARIABLE;
        }
        Type_Kind kind = (Type_Kind)types->kinds[type];
        u32 element = TYPE_INVALID;
        if (kind == KIND_ARRAY || kind == KIND_SOA) {
            element = types->elements[type];
        } else if (kind == KIND_SIMD) {
            // A lane reads; simd_replace changes it.
            element = types->elements[type];
            mode = MODE_VALUE;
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
            } else if (!type_is_integer(types, index.type) && types->kinds[index.type] != KIND_ENUM) {
                // An enumeration indexes by its value, as in Odin.
                error_with_type(c, s->node_b[node], "an index is an integer or an enumeration, not", index.type);
            } else if (type_is_untyped(types, index.type)) {
                convert_to(c, s->node_b[node], &index, TYPE_INT, "the index");
            }
            bool counted = kind == KIND_ARRAY || kind == KIND_SIMD || (kind == KIND_SOA && !(types->counts[type] == 0));
            if (index.mode == MODE_CONSTANT && counted && types->bases[type] == 0) {
                Int128 v = k->integers[index.constant];
                if (int128_is_negative(v) || v.high != 0 || v.low >= types->counts[type]) error_at(c, s->node_b[node], "this index is past the end of the array");
            }
            // An index that the code checks: its failure reads the context.
            if ((index.mode != MODE_CONSTANT || !counted) && kind != KIND_MULTI_POINTER && !c->bounds_off) assertion_context(c, node);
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
    if (ok && (kind == KIND_STRUCT || kind == KIND_ANY)) {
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
                    suggest_field(c, type, token_text(s, s->node_tokens[name_node]));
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
    } else if (ok && kind == KIND_BIT_SET) {
        // {.A, .B}: the bits of the values; a constant when each is one.
        u32 element = types->elements[type];
        bool all_constant = true;
        Int128 bits = int128_from_u64(0);
        bool bits_ok = true;
        for (u32 i = 0; i < count && bits_ok; i++) {
            Operand value = check_value_of_type(c, items[i], element, "the value has the type");
            if (value.mode == MODE_INVALID) {
                bits_ok = false;
            } else if (value.mode == MODE_CONSTANT) {
                u64 bit = k->integers[value.constant].low - types->counts[type];
                if (bit >= types->sizes[type] * 8) error_at(c, items[i], "this value is outside the bit set");
                else bits = int128_or(bits, int128_shift_left(int128_from_u64(1), (u32)bit));
            } else {
                all_constant = false;
            }
        }
        ok = false;
        if (bits_ok && all_constant) {
            result.mode = MODE_CONSTANT;
            result.type = type;
            result.constant = constant_integer(c, bits);
        } else if (bits_ok) {
            result.mode = MODE_VALUE;
            result.type = type;
        }
    } else if (ok && (kind == KIND_ARRAY || kind == KIND_SIMD)) {
        u32 element = types->elements[type];
        u64 length = types->counts[type];
        u32 index_type = types->bases[type] != 0 ? types->bases[type] : TYPE_INT;
        u64 lowest = type_enumerated_lowest(types, type);
        u64 next = 0;
        for (u32 i = 0; i < count && ok; i++) {
            u32 item = items[i];
            u32 value = item;
            if (s->node_kinds[item] == NODE_FIELD_VALUE) {
                Operand index = check_expression(c, s->node_a[item], index_type);
                if (index.mode != MODE_CONSTANT || k->kinds[index.constant] != CONSTANT_INTEGER) {
                    error_at(c, s->node_a[item], "the index of an element is a constant integer");
                    ok = false;
                } else {
                    convert_to(c, s->node_a[item], &index, index_type, "the index");
                    next = k->integers[index.constant].low - lowest;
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
    } else if (ok && kind == KIND_SLICE) {
        // []T{...}: its elements live in an array of the procedure, or, at the
        // level of the file, in an array of the section of the variable, as in
        // Odin; an element may name its index, and the length follows the last one.
        u32 element = types->elements[type];
        for (u32 i = 0; i < count && ok; i++) {
            u32 item = items[i];
            u32 value = item;
            if (s->node_kinds[item] == NODE_FIELD_VALUE) {
                Operand index = check_expression(c, s->node_a[item], TYPE_INT);
                if (index.mode != MODE_CONSTANT || k->kinds[index.constant] != CONSTANT_INTEGER || int128_is_negative(k->integers[index.constant])) {
                    error_at(c, s->node_a[item], "the index of an element is a constant integer, 0 or more");
                    ok = false;
                } else {
                    convert_to(c, s->node_a[item], &index, TYPE_INT, "the index");
                }
                value = s->node_b[item];
            }
            if (ok) check_value_of_type(c, value, element, "the element has the type");
        }
    } else if (ok && count == 0) {
        // {}: the zero of any type, as in Odin.
        // A scalar is a constant zero; the rest is a value of zero bytes.
        bool integer_like = type_is_integer(types, type) || kind == KIND_ENUM || type_is_boolean(types, type);
        result.type = type;
        if (integer_like) {
            result.mode = MODE_CONSTANT;
            result.constant = constant_integer(c, int128_from_u64(0));
            ok = false;
        } else if (type_is_float(types, type)) {
            result.mode = MODE_CONSTANT;
            result.constant = constant_float(c, 0.0);
            ok = false;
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
        if (types->kinds[type] == KIND_POINTER && pointer_reaches_sequence(types, type)) type = types->elements[type];
        Type_Kind kind = (Type_Kind)types->kinds[type];
        if (type_is_untyped(types, operand.type)) {
            convert_to(c, operand_node, &operand, TYPE_STRING, "the value");
            type = TYPE_STRING;
            kind = KIND_STRING;
        }
        bool soa_array = kind == KIND_SOA && !(types->counts[type] == 0);
        if ((kind == KIND_ARRAY || soa_array) && operand.mode != MODE_VARIABLE && types->kinds[operand.type] != KIND_POINTER) {
            error_at(c, node, "a slice of an array takes an array with an address: a variable");
        } else if (kind == KIND_SOA) {
            if (soa_array && types->kinds[operand.type] != KIND_POINTER) mark_address_taken(c, operand_node);
            // A slice of a #soa array or of a #soa slice: a #soa slice.
            result.mode = MODE_VALUE;
            result.type = type_soa_slice(types, types->elements[type]);
        } else if (kind == KIND_MULTI_POINTER && high == 0) {
            // p[low:] of a multi-pointer has no end to count: a multi-pointer, as in Odin.
            result.mode = MODE_VALUE;
            result.type = type;
        } else if (kind == KIND_ARRAY || kind == KIND_SLICE || kind == KIND_MULTI_POINTER) {
            if (kind == KIND_ARRAY && types->kinds[operand.type] != KIND_POINTER) mark_address_taken(c, operand_node);
            result.mode = MODE_VALUE;
            result.type = type_slice(types, types->elements[type]);
        } else if (kind == KIND_STRING) {
            result.mode = MODE_VALUE;
            result.type = TYPE_STRING;
        } else {
            error_with_type(c, node, "a slice takes an array, a slice, a string or a multi-pointer, not", operand.type);
        }
        u32 ends[2] = {low, high};
        for (u32 i = 0; i < 2; i++) {
            if (ends[i] != 0) {
                Operand end = check_expression(c, ends[i], TYPE_INT);
                if (end.mode != MODE_INVALID && !type_is_integer(types, end.type)) error_with_type(c, ends[i], "an end of a slice is an integer, not", end.type);
                else if (end.mode != MODE_INVALID && type_is_untyped(types, end.type)) convert_to(c, ends[i], &end, TYPE_INT, "the end of the slice");
            }
        }
    }
    if (result.mode != MODE_INVALID && types->kinds[result.type] != KIND_MULTI_POINTER && !c->bounds_off) assertion_context(c, node);
    record(c, node, result);
    return result;
}

// u.(T): the value of the variant T of the union, or a trap.
Operand check_type_assertion(Checker *c, u32 node) {
    Source *s = c->source;
    Types *types = c->types;
    Operand operand = check_expression(c, s->node_a[node], TYPE_INVALID);
    Operand result = invalid_operand();
    if (operand.mode != MODE_INVALID) {
        u32 type = operand.type;
        // p.(T) of a pointer to a union reads the union, as in Odin.
        if (types->kinds[type] == KIND_POINTER && types->kinds[types->elements[type]] == KIND_UNION) type = types->elements[type];
        if (types->kinds[type] != KIND_UNION) {
            error_with_type(c, node, "a type assertion takes a union, not", type);
        } else {
            u32 variant = TYPE_INVALID;
            if (s->node_b[node] == 0) {
                // u.?: the one variant of the union.
                if (types->field_counts[type] != 1) error_with_type(c, node, ".? takes a union of one variant, not", type);
                else variant = types->field_types[types->field_firsts[type]];
            } else {
                variant = check_type(c, s->node_b[node]);
                bool found = false;
                for (u32 i = 0; i < types->field_counts[type]; i++) {
                    if (types->field_types[types->field_firsts[type] + i] == variant) found = true;
                }
                if (variant != TYPE_INVALID && !found) error_with_type(c, s->node_b[node], "the union has no variant of this type", variant);
                if (!found) variant = TYPE_INVALID;
            }
            if (variant != TYPE_INVALID) {
                result.mode = MODE_VALUE;
                result.type = variant;
            }
        }
    }
    record(c, node, result);
    return result;
}

// The results of x or_return, x or_else y, x or_break: x gives values whose
// last one says the failure: a boolean (false fails), or an error (not zero fails).
static u32 failure_value_type(Checker *c, u32 type, u32 *value_type) {
    Types *types = c->types;
    u32 result = TYPE_INVALID;
    *value_type = TYPE_INVALID;
    if (types->kinds[type] == KIND_TUPLE && types->field_counts[type] >= 2) {
        u32 first = types->field_firsts[type];
        u32 count = types->field_counts[type];
        result = types->field_types[first + count - 1];
        if (count == 2) *value_type = types->field_types[first];
        else *value_type = type_tuple(types, first, count - 1);
    }
    return result;
}

static bool failure_type_allowed(Types *types, u32 type) {
    Type_Kind kind = (Type_Kind)types->kinds[type];
    return kind == KIND_BOOLEAN || kind == KIND_ENUM || kind == KIND_UNION || kind == KIND_POINTER || kind == KIND_RAWPTR || kind == KIND_INTEGER;
}

Operand check_or(Checker *c, u32 node, u32 expected) {
    Source *s = c->source;
    Types *types = c->types;
    Node_Kind kind = (Node_Kind)s->node_kinds[node];
    Operand operand = check_expression(c, s->node_a[node], TYPE_INVALID);
    Operand result = invalid_operand();
    if (operand.mode != MODE_INVALID) {
        u32 value_type;
        u32 failure = failure_value_type(c, operand.type, &value_type);
        // u.(T), u.?, &u.(T), and &u.? give their variant (or pointer) and whether the union holds it, as in Odin.
        u32 inner = s->node_a[node];
        bool is_assert = s->node_kinds[inner] == NODE_TYPE_ASSERTION ||
                         (s->node_kinds[inner] == NODE_ADDRESS && s->node_kinds[s->node_a[inner]] == NODE_TYPE_ASSERTION);
        if (is_assert && operand.mode == MODE_VALUE) {
            failure = TYPE_BOOL;
            value_type = operand.type;
        }
        // A call with one result, the failure: or_return and or_break give no value.
        bool single = failure == TYPE_INVALID && kind != NODE_OR_ELSE && operand.mode == MODE_VALUE && s->node_kinds[s->node_a[node]] == NODE_CALL &&
                      failure_type_allowed(types, operand.type);
        if (single) {
            failure = operand.type;
            value_type = TYPE_VOID;
        }
        if (failure == TYPE_INVALID || !failure_type_allowed(types, failure)) {
            error_with_type(c, node, "this takes the results of a call whose last one is a boolean or an error, not", operand.type);
        } else if (kind == NODE_OR_RETURN) {
            u32 procedure_type = c->procedure_type;
            u32 result_count = types->result_counts[procedure_type];
            u32 last = result_count > 0 ? types->field_types[types->field_firsts[procedure_type] + types->field_counts[procedure_type] + result_count - 1] : TYPE_INVALID;
            if (c->procedure == NO_PROCEDURE || result_count == 0) {
                error_at(c, node, "or_return is in a procedure whose last result takes the error");
            } else if (last != failure && types->kinds[failure] != KIND_BOOLEAN) {
                error_with_type(c, node, "the last result of the procedure is not the type of the error", failure);
            } else if (types->kinds[failure] == KIND_BOOLEAN && types->kinds[last] != KIND_BOOLEAN) {
                error_at(c, node, "or_return of a boolean needs a procedure whose last result is a boolean");
            } else {
                result.mode = MODE_VALUE;
                result.type = value_type;
            }
        } else if (kind == NODE_OR_ELSE) {
            Operand fallback = check_value_of_type(c, s->node_b[node], value_type, "the value of or_else has the type");
            if (fallback.mode != MODE_INVALID) {
                result.mode = MODE_VALUE;
                result.type = value_type;
            }
        } else {
            result.mode = MODE_VALUE;
            result.type = value_type;
        }
        if (types->kinds[value_type] == KIND_TUPLE && kind == NODE_OR_ELSE) error_at(c, node, "or_else takes a call with two results");
        if (single && result.mode == MODE_VALUE) result.mode = MODE_NO_VALUE;
    }
    (void)expected;
    record(c, node, result);
    return result;
}
