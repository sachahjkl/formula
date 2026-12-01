#include "ir.h"

static u32 ir_add(Ir *ir, Ir_Op op, Type type, u32 a, u32 b, i64 constant) {
    ASSERT(ir->count < ir->capacity);
    u32 value = ir->count++;
    ir->ops[value] = (u8)op;
    ir->types[value] = (u8)type;
    ir->a[value] = a;
    ir->b[value] = b;
    ir->constants[value] = constant;
    return value;
}

static u32 ir_constant(Ir *ir, Type type, u64 value) {
    return ir_add(ir, IR_CONSTANT, type, IR_NO_VALUE, IR_NO_VALUE, type_extend(type, value));
}

static u32 ir_binary(Ir *ir, Ir_Op op, Type type, u32 a, u32 b) {
    if (ir->ops[a] == IR_CONSTANT && ir->ops[b] == IR_CONSTANT) {
        // Wrapping arithmetic on 64 bits, then the width of the type: the
        // same result as the machine code that the fold replaces.
        u64 x = (u64)ir->constants[a];
        u64 y = (u64)ir->constants[b];
        u64 result = op == IR_ADD ? x + y : op == IR_SUBTRACT ? x - y : x * y;
        return ir_constant(ir, type, result);
    }
    return ir_add(ir, op, type, a, b, 0);
}

static u32 lower_expression(Program *program, Ir *ir, u32 node) {
    Source *s = &program->source;
    Type type = (Type)program->node_types[node];
    switch ((Node_Kind)s->node_kinds[node]) {
    case NODE_INTEGER:
        return ir_constant(ir, type, program->node_values[node]);
    case NODE_NAME:
        // The parameters are the values 0 to n - 1.
        return (u32)program->node_values[node];
    case NODE_NEGATE: {
        u32 operand = lower_expression(program, ir, s->node_a[node]);
        if (ir->ops[operand] == IR_CONSTANT) return ir_constant(ir, type, (u64)0 - (u64)ir->constants[operand]);
        return ir_add(ir, IR_NEGATE, type, operand, IR_NO_VALUE, 0);
    }
    case NODE_BINARY: {
        u32 left = lower_expression(program, ir, s->node_a[node]);
        u32 right = lower_expression(program, ir, s->node_b[node]);
        Token_Kind operator_kind = (Token_Kind)s->token_kinds[s->node_tokens[node]];
        Ir_Op op = operator_kind == TOKEN_PLUS ? IR_ADD : operator_kind == TOKEN_MINUS ? IR_SUBTRACT : IR_MULTIPLY;
        return ir_binary(ir, op, type, left, right);
    }
    default:
        ASSERT(false);
        return IR_NO_VALUE;
    }
}

void lower(Arena *scratch, Program *program, u32 procedure, Ir *ir) {
    Source *s = &program->source;
    u32 node = program->procedure_nodes[procedure];
    // The nodes are in post-order, so the nodes of a procedure are the ones
    // after the procedure before it. Each gives one instruction at most; the
    // parameters and the return add theirs. A bound of the whole file here
    // makes each procedure pay for the file.
    u32 first_node = procedure == 0 ? 1 : program->procedure_nodes[procedure - 1] + 1;
    ir->capacity = node - first_node + PARAMETER_MOST + 2;
    ir->ops = ARENA_PUSH_ARRAY(scratch, u8, ir->capacity);
    ir->types = ARENA_PUSH_ARRAY(scratch, u8, ir->capacity);
    ir->a = ARENA_PUSH_ARRAY(scratch, u32, ir->capacity);
    ir->b = ARENA_PUSH_ARRAY(scratch, u32, ir->capacity);
    ir->constants = ARENA_PUSH_ARRAY(scratch, i64, ir->capacity);
    ir->count = 0;

    u32 parameter_count = program->parameter_counts[procedure];
    for (u32 i = 0; i < parameter_count; i++) {
        ir_add(ir, IR_PARAMETER, (Type)program->parameter_types[procedure * PARAMETER_MOST + i], i, IR_NO_VALUE, 0);
    }
    u32 first = s->node_a[node];
    u32 body = s->extra.items[first + 2 + parameter_count];
    bool returned = false;
    for (u32 i = 0; i < s->node_b[body]; i++) {
        u32 statement = s->extra.items[s->node_a[body] + i];
        u32 value = s->node_a[statement] == 0 ? IR_NO_VALUE : lower_expression(program, ir, s->node_a[statement]);
        ir_add(ir, IR_RETURN, (Type)program->result_types[procedure], value, IR_NO_VALUE, 0);
        returned = true;
    }
    if (!returned) ir_add(ir, IR_RETURN, TYPE_NONE, IR_NO_VALUE, IR_NO_VALUE, 0);
}
