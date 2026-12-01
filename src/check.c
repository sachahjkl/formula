// The typecheck of this layer: integer types, parameters, and a return at
// the end of each procedure that has a result.
#include "program.h"

const Type_Info type_infos[TYPE_COUNT] = {
    [TYPE_NONE] = {"none", 0, false},
    [TYPE_I8] = {"i8", 1, true},
    [TYPE_I16] = {"i16", 2, true},
    [TYPE_I32] = {"i32", 4, true},
    [TYPE_I64] = {"i64", 8, true},
    [TYPE_U8] = {"u8", 1, false},
    [TYPE_U16] = {"u16", 2, false},
    [TYPE_U32] = {"u32", 4, false},
    [TYPE_U64] = {"u64", 8, false},
    [TYPE_INT] = {"int", 8, true},
    [TYPE_UINT] = {"uint", 8, false},
};

i64 type_extend(Type type, u64 value) {
    u32 bits = (u32)type_infos[type].size * 8;
    if (bits == 0 || bits == 64) return (i64)value;
    u64 mask = ((u64)1 << bits) - 1;
    value &= mask;
    if (type_infos[type].is_signed && (value >> (bits - 1)) != 0) value |= ~mask;
    return (i64)value;
}

Text procedure_name(Program *program, u32 procedure) {
    Source *s = &program->source;
    return token_text(s, s->node_tokens[program->procedure_nodes[procedure]]);
}

u32 procedure_find(Program *program, Text name) {
    for (u32 i = 0; i < program->procedure_count; i++) {
        if (text_equal(procedure_name(program, i), name)) return i;
    }
    return 0xFFFFFFFFu;
}

typedef struct Checker {
    Program *program;
    Source *source;
    u32 procedure;
} Checker;

static void error_at_node(Checker *c, u32 node, const char *message) {
    source_error(c->source, c->source->token_starts[c->source->node_tokens[node]], message);
}

static Type type_of_name(Text name) {
    for (u32 t = 1; t < TYPE_COUNT; t++) {
        if (text_equal(name, text_of_c(type_infos[t].name))) return (Type)t;
    }
    return TYPE_NONE;
}

static Type check_type(Checker *c, u32 node) {
    Type type = type_of_name(token_text(c->source, c->source->node_tokens[node]));
    if (type == TYPE_NONE) error_at_node(c, node, "this type is unknown: this layer of the compiler knows the integer types");
    c->program->node_types[node] = (u8)type;
    return type;
}

static bool digit_value(u8 byte, u32 base, u32 *value) {
    u32 v;
    if (byte >= '0' && byte <= '9') {
        v = byte - '0';
    } else if (byte >= 'a' && byte <= 'f') {
        v = byte - 'a' + 10;
    } else if (byte >= 'A' && byte <= 'F') {
        v = byte - 'A' + 10;
    } else {
        return false;
    }
    if (v >= base) return false;
    *value = v;
    return true;
}

// The value of an integer literal: decimal, 0x, 0o, 0b, with '_' between digits.
static bool literal_value(Text text, u64 *value) {
    u32 base = 10;
    u64 i = 0;
    if (text.count > 2 && text.bytes[0] == '0') {
        u8 prefix = text.bytes[1];
        if (prefix == 'x') base = 16;
        if (prefix == 'o') base = 8;
        if (prefix == 'b') base = 2;
        if (base != 10) i = 2;
    }
    u64 result = 0;
    bool any_digit = false;
    for (; i < text.count; i++) {
        if (text.bytes[i] == '_') continue;
        u32 digit;
        if (!digit_value(text.bytes[i], base, &digit)) return false;
        if (result > (0xFFFFFFFFFFFFFFFFu - digit) / base) return false;
        result = result * base + digit;
        any_digit = true;
    }
    *value = result;
    return any_digit;
}

// The most magnitude that a literal of the type can have, with its sign.
static u64 literal_most(Type type, bool negated) {
    Type_Info info = type_infos[type];
    u32 bits = (u32)info.size * 8;
    if (!info.is_signed) return negated ? 0 : (bits == 64 ? 0xFFFFFFFFFFFFFFFFu : ((u64)1 << bits) - 1);
    u64 half = (u64)1 << (bits - 1);
    return negated ? half : half - 1;
}

static void check_expression(Checker *c, u32 node, Type expected, bool negated) {
    Source *s = c->source;
    Program *program = c->program;
    switch ((Node_Kind)s->node_kinds[node]) {
    case NODE_INTEGER: {
        u64 value;
        if (!literal_value(token_text(s, s->node_tokens[node]), &value)) {
            error_at_node(c, node, "this integer literal is not valid or does not fit in 64 bits");
            return;
        }
        if (value > literal_most(expected, negated)) {
            error_at_node(c, node, "this integer literal does not fit in the type");
            return;
        }
        program->node_values[node] = value;
        program->node_types[node] = (u8)expected;
        return;
    }
    case NODE_NAME: {
        Text name = token_text(s, s->node_tokens[node]);
        u32 procedure_node = program->procedure_nodes[c->procedure];
        u32 first = s->node_a[procedure_node];
        u32 count = s->extra.items[first];
        for (u32 i = 0; i < count; i++) {
            u32 parameter = s->extra.items[first + 1 + i];
            if (text_equal(token_text(s, s->node_tokens[parameter]), name)) {
                Type type = (Type)program->node_types[parameter];
                if (type != expected) {
                    error_at_node(c, node, "this value has another type than the one expected here");
                    return;
                }
                program->node_values[node] = i;
                program->node_types[node] = (u8)type;
                return;
            }
        }
        error_at_node(c, node, "this name is not declared");
        return;
    }
    case NODE_NEGATE:
        if (!type_infos[expected].is_signed && s->node_kinds[s->node_a[node]] == NODE_INTEGER) {
            error_at_node(c, node, "a negative literal does not fit in an unsigned type");
            return;
        }
        check_expression(c, s->node_a[node], expected, !negated);
        program->node_types[node] = (u8)expected;
        return;
    case NODE_BINARY:
        check_expression(c, s->node_a[node], expected, false);
        check_expression(c, s->node_b[node], expected, false);
        program->node_types[node] = (u8)expected;
        return;
    default:
        error_at_node(c, node, "this node is not an expression");
        return;
    }
}

static void check_procedure(Checker *c) {
    Source *s = c->source;
    Program *program = c->program;
    u32 node = program->procedure_nodes[c->procedure];
    u32 first = s->node_a[node];
    u32 parameter_count = s->extra.items[first];
    if (parameter_count > PARAMETER_MOST) {
        error_at_node(c, node, "this layer of the compiler passes 6 parameters at most");
        return;
    }
    program->parameter_counts[c->procedure] = parameter_count;
    for (u32 i = 0; i < parameter_count; i++) {
        u32 parameter = s->extra.items[first + 1 + i];
        Type type = check_type(c, s->node_a[parameter]);
        program->node_types[parameter] = (u8)type;
        program->parameter_types[c->procedure * PARAMETER_MOST + i] = (u8)type;
        for (u32 j = 0; j < i; j++) {
            u32 other = s->extra.items[first + 1 + j];
            if (text_equal(token_text(s, s->node_tokens[parameter]), token_text(s, s->node_tokens[other]))) {
                error_at_node(c, parameter, "two parameters have this name");
            }
        }
    }
    u32 result_node = s->extra.items[first + 1 + parameter_count];
    Type result = result_node == 0 ? TYPE_NONE : check_type(c, result_node);
    program->result_types[c->procedure] = (u8)result;

    u32 body = s->extra.items[first + 2 + parameter_count];
    u32 statement_count = s->node_b[body];
    bool returned = false;
    for (u32 i = 0; i < statement_count; i++) {
        u32 statement = s->extra.items[s->node_a[body] + i];
        if (returned) {
            error_at_node(c, statement, "this statement comes after a return, so it never runs");
            return;
        }
        u32 value = s->node_a[statement];
        if (result == TYPE_NONE && value != 0) {
            error_at_node(c, statement, "this procedure has no result, so its return gives no value");
        } else if (result != TYPE_NONE && value == 0) {
            error_at_node(c, statement, "this return needs a value of the result type");
        } else if (value != 0) {
            check_expression(c, value, result, false);
        }
        returned = true;
    }
    if (result != TYPE_NONE && !returned) error_at_node(c, body, "the procedure has a result, so its body must end with a return");
}

bool check(Arena *arena, Program *program) {
    Source *s = &program->source;
    program->node_types = ARENA_PUSH_ARRAY(arena, u8, s->node_count);
    program->node_values = ARENA_PUSH_ARRAY(arena, u64, s->node_count);
    program->procedure_count = s->node_b[s->root];
    program->procedure_nodes = s->extra.items + s->node_a[s->root];
    program->result_types = ARENA_PUSH_ARRAY(arena, u8, program->procedure_count);
    program->parameter_counts = ARENA_PUSH_ARRAY(arena, u32, program->procedure_count);
    program->parameter_types = ARENA_PUSH_ARRAY(arena, u8, (u64)program->procedure_count * PARAMETER_MOST);

    Checker c = {program, s, 0};
    // The scope of the file: open addressing on the hash of each name. Its
    // order never reaches an output; the procedures keep the order of the source.
    u32 capacity = 16;
    while (capacity < program->procedure_count * 2) capacity *= 2;
    u32 *slots = ARENA_PUSH_ARRAY(arena, u32, capacity);
    for (u32 i = 0; i < program->procedure_count; i++) {
        Text name = procedure_name(program, i);
        u32 slot = text_hash(name) & (capacity - 1);
        for (;;) {
            if (slots[slot] == 0) {
                slots[slot] = i + 1;
                break;
            }
            if (text_equal(procedure_name(program, slots[slot] - 1), name)) {
                error_at_node(&c, program->procedure_nodes[i], "a declaration has this name already");
                break;
            }
            slot = (slot + 1) & (capacity - 1);
        }
        c.procedure = i;
        check_procedure(&c);
    }
    return s->error_count == 0;
}

bool compile(Arena *arena, Arena *scratch, Text path, Text text, Output *diagnostics, Program *program) {
    memset(program, 0, sizeof(*program));
    program->source.path = path;
    program->source.text = text;
    program->source.diagnostics = diagnostics;
    if (!lex(arena, &program->source)) return false;
    if (!parse(arena, &program->source)) return false;
    if (!check(arena, program)) return false;
    return generate(arena, scratch, program);
}
