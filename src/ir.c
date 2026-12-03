// Core IR opcode metadata, constructors, operand resolution, and decoded
// memory accesses shared by lowering, optimization, and code generation.
#include "ir.h"

const Ir_Op_Info ir_op_info[IR_OP_COUNT] = {
    [IR_NOP]              = {"nop",              IR_FIELD_NONE,  IR_FIELD_NONE,  IR_FIELD_NONE,  0},
    [IR_CONSTANT]         = {"constant",         IR_FIELD_NONE,  IR_FIELD_NONE,  IR_FIELD_NONE,  0},
    [IR_PARAMETER]        = {"parameter",        IR_FIELD_IMM,   IR_FIELD_NONE,  IR_FIELD_NONE,  IR_OP_HAS_EFFECT | IR_OP_HAS_RESULT},
    [IR_PHI]              = {"phi",              IR_FIELD_NONE,  IR_FIELD_NONE,  IR_FIELD_LIST,  IR_OP_HAS_RESULT},
    [IR_ADD]              = {"add",              IR_FIELD_VALUE, IR_FIELD_VALUE, IR_FIELD_NONE,  IR_OP_HAS_RESULT | IR_OP_COMMUTATIVE},
    [IR_SUBTRACT]         = {"subtract",         IR_FIELD_VALUE, IR_FIELD_VALUE, IR_FIELD_NONE,  IR_OP_HAS_RESULT},
    [IR_MULTIPLY]         = {"multiply",         IR_FIELD_VALUE, IR_FIELD_VALUE, IR_FIELD_NONE,  IR_OP_HAS_RESULT | IR_OP_COMMUTATIVE},
    [IR_DIVIDE]           = {"divide",           IR_FIELD_VALUE, IR_FIELD_VALUE, IR_FIELD_NONE,  IR_OP_HAS_EFFECT | IR_OP_HAS_RESULT},
    [IR_REMAINDER]        = {"remainder",        IR_FIELD_VALUE, IR_FIELD_VALUE, IR_FIELD_NONE,  IR_OP_HAS_EFFECT | IR_OP_HAS_RESULT},
    [IR_AND]              = {"and",              IR_FIELD_VALUE, IR_FIELD_VALUE, IR_FIELD_NONE,  IR_OP_HAS_RESULT | IR_OP_COMMUTATIVE},
    [IR_OR]               = {"or",               IR_FIELD_VALUE, IR_FIELD_VALUE, IR_FIELD_NONE,  IR_OP_HAS_RESULT | IR_OP_COMMUTATIVE},
    [IR_XOR]              = {"xor",              IR_FIELD_VALUE, IR_FIELD_VALUE, IR_FIELD_NONE,  IR_OP_HAS_RESULT | IR_OP_COMMUTATIVE},
    [IR_SHIFT_LEFT]       = {"shift_left",       IR_FIELD_VALUE, IR_FIELD_VALUE, IR_FIELD_IMM,   IR_OP_HAS_RESULT},
    [IR_SHIFT_RIGHT]      = {"shift_right",      IR_FIELD_VALUE, IR_FIELD_VALUE, IR_FIELD_IMM,   IR_OP_HAS_RESULT},
    [IR_NEGATE]           = {"negate",           IR_FIELD_VALUE, IR_FIELD_NONE,  IR_FIELD_NONE,  IR_OP_HAS_RESULT},
    [IR_NOT]              = {"not",              IR_FIELD_VALUE, IR_FIELD_NONE,  IR_FIELD_NONE,  IR_OP_HAS_RESULT},
    [IR_EQUAL]            = {"equal",            IR_FIELD_VALUE, IR_FIELD_VALUE, IR_FIELD_NONE,  IR_OP_HAS_RESULT | IR_OP_COMMUTATIVE},
    [IR_NOT_EQUAL]        = {"not_equal",        IR_FIELD_VALUE, IR_FIELD_VALUE, IR_FIELD_NONE,  IR_OP_HAS_RESULT | IR_OP_COMMUTATIVE},
    [IR_LESS]             = {"less",             IR_FIELD_VALUE, IR_FIELD_VALUE, IR_FIELD_NONE,  IR_OP_HAS_RESULT},
    [IR_LESS_EQUAL]       = {"less_equal",       IR_FIELD_VALUE, IR_FIELD_VALUE, IR_FIELD_NONE,  IR_OP_HAS_RESULT},
    [IR_GREATER]          = {"greater",          IR_FIELD_VALUE, IR_FIELD_VALUE, IR_FIELD_NONE,  IR_OP_HAS_RESULT},
    [IR_GREATER_EQUAL]    = {"greater_equal",    IR_FIELD_VALUE, IR_FIELD_VALUE, IR_FIELD_NONE,  IR_OP_HAS_RESULT},
    [IR_CONVERT]          = {"convert",          IR_FIELD_VALUE, IR_FIELD_NONE,  IR_FIELD_NONE,  IR_OP_HAS_RESULT},
    [IR_SELECT]           = {"select",           IR_FIELD_VALUE, IR_FIELD_VALUE, IR_FIELD_VALUE, IR_OP_HAS_RESULT},
    [IR_SLOT]             = {"slot",             IR_FIELD_IMM,   IR_FIELD_IMM,   IR_FIELD_NONE,  0},
    [IR_LOAD]             = {"load",             IR_FIELD_VALUE, IR_FIELD_NONE,  IR_FIELD_VALUE, IR_OP_HAS_RESULT},
    [IR_STORE]            = {"store",            IR_FIELD_VALUE, IR_FIELD_VALUE, IR_FIELD_VALUE, IR_OP_HAS_EFFECT},
    [IR_CALL]             = {"call",             IR_FIELD_PROC,  IR_FIELD_VALUE, IR_FIELD_LIST,  IR_OP_HAS_EFFECT | IR_OP_HAS_RESULT | IR_OP_CALL},
    [IR_RESULT]           = {"result",           IR_FIELD_VALUE, IR_FIELD_IMM,   IR_FIELD_NONE,  IR_OP_HAS_RESULT},
    [IR_JUMP]             = {"jump",             IR_FIELD_BLOCK, IR_FIELD_NONE,  IR_FIELD_NONE,  IR_OP_HAS_EFFECT | IR_OP_TERMINATOR},
    [IR_BRANCH]           = {"branch",           IR_FIELD_VALUE, IR_FIELD_BLOCK, IR_FIELD_BLOCK, IR_OP_HAS_EFFECT | IR_OP_TERMINATOR},
    [IR_RETURN]           = {"return",           IR_FIELD_NONE,  IR_FIELD_NONE,  IR_FIELD_LIST,  IR_OP_HAS_EFFECT | IR_OP_TERMINATOR},
    [IR_TRAP]             = {"trap",             IR_FIELD_NONE,  IR_FIELD_NONE,  IR_FIELD_NONE,  IR_OP_HAS_EFFECT | IR_OP_TERMINATOR},
    [IR_COPY]             = {"copy",             IR_FIELD_VALUE, IR_FIELD_VALUE, IR_FIELD_IMM,   IR_OP_HAS_EFFECT},
    [IR_ZERO]             = {"zero",             IR_FIELD_VALUE, IR_FIELD_NONE,  IR_FIELD_IMM,   IR_OP_HAS_EFFECT},
    [IR_BOUNDS]           = {"bounds",           IR_FIELD_VALUE, IR_FIELD_VALUE, IR_FIELD_IMM,   IR_OP_HAS_EFFECT},
    [IR_DATA]             = {"data",             IR_FIELD_IMM,   IR_FIELD_IMM,   IR_FIELD_NONE,  0},
    [IR_PROCEDURE]        = {"procedure",        IR_FIELD_PROC,  IR_FIELD_NONE,  IR_FIELD_NONE,  0},
    [IR_CALL_INDIRECT]    = {"call_indirect",    IR_FIELD_VALUE, IR_FIELD_VALUE, IR_FIELD_LIST,  IR_OP_HAS_EFFECT | IR_OP_HAS_RESULT | IR_OP_CALL},
    [IR_CONTEXT]          = {"context",          IR_FIELD_NONE,  IR_FIELD_NONE,  IR_FIELD_NONE,  IR_OP_HAS_RESULT},
    [IR_SET_CONTEXT]      = {"set_context",      IR_FIELD_VALUE, IR_FIELD_NONE,  IR_FIELD_NONE,  IR_OP_HAS_EFFECT},
    [IR_ATOMIC]           = {"atomic",           IR_FIELD_VALUE, IR_FIELD_VALUE, IR_FIELD_VALUE, IR_OP_HAS_EFFECT | IR_OP_HAS_RESULT},
    [IR_FENCE]            = {"fence",            IR_FIELD_NONE,  IR_FIELD_NONE,  IR_FIELD_NONE,  IR_OP_HAS_EFFECT},
    [IR_CYCLES]           = {"cycles",           IR_FIELD_NONE,  IR_FIELD_NONE,  IR_FIELD_NONE,  IR_OP_HAS_EFFECT | IR_OP_HAS_RESULT},
    [IR_CPUID]            = {"cpuid",            IR_FIELD_VALUE, IR_FIELD_VALUE, IR_FIELD_NONE,  IR_OP_HAS_EFFECT | IR_OP_HAS_RESULT},
    [IR_XGETBV]           = {"xgetbv",           IR_FIELD_VALUE, IR_FIELD_NONE,  IR_FIELD_NONE,  IR_OP_HAS_EFFECT | IR_OP_HAS_RESULT},
    [IR_RDRAND]           = {"rdrand",           IR_FIELD_NONE,  IR_FIELD_NONE,  IR_FIELD_NONE,  IR_OP_HAS_EFFECT | IR_OP_HAS_RESULT},
    [IR_RDSEED]           = {"rdseed",           IR_FIELD_NONE,  IR_FIELD_NONE,  IR_FIELD_NONE,  IR_OP_HAS_EFFECT | IR_OP_HAS_RESULT},
    [IR_BREAKPOINT]       = {"breakpoint",       IR_FIELD_NONE,  IR_FIELD_NONE,  IR_FIELD_NONE,  IR_OP_HAS_EFFECT},
    [IR_SYSCALL]          = {"syscall",          IR_FIELD_NONE,  IR_FIELD_NONE,  IR_FIELD_LIST,  IR_OP_HAS_EFFECT | IR_OP_HAS_RESULT | IR_OP_CALL},
    [IR_HOST]             = {"host",             IR_FIELD_IMM,   IR_FIELD_NONE,  IR_FIELD_LIST,  IR_OP_HAS_EFFECT | IR_OP_HAS_RESULT | IR_OP_CALL},
    [IR_MULTIPLY_HIGH]    = {"multiply_high",    IR_FIELD_VALUE, IR_FIELD_VALUE, IR_FIELD_NONE,  IR_OP_HAS_RESULT | IR_OP_COMMUTATIVE},
    [IR_VECTOR]           = {"vector",           IR_FIELD_VALUE, IR_FIELD_VALUE, IR_FIELD_VALUE, IR_OP_HAS_EFFECT},
    [IR_VECTOR_LOAD]      = {"vector_load",      IR_FIELD_VALUE, IR_FIELD_NONE,  IR_FIELD_VALUE, IR_OP_HAS_EFFECT | IR_OP_HAS_RESULT},
    [IR_VECTOR_STORE]     = {"vector_store",     IR_FIELD_VALUE, IR_FIELD_VALUE, IR_FIELD_VALUE, IR_OP_HAS_EFFECT},
    [IR_VECTOR_VALUE]     = {"vector_value",     IR_FIELD_VALUE, IR_FIELD_VALUE, IR_FIELD_TYPE,  IR_OP_HAS_RESULT},
    [IR_VECTOR_EXTRACT]   = {"vector_extract",   IR_FIELD_VALUE, IR_FIELD_NONE,  IR_FIELD_IMM,   IR_OP_HAS_RESULT},
    [IR_VECTOR_INSERT]    = {"vector_insert",    IR_FIELD_VALUE, IR_FIELD_VALUE, IR_FIELD_IMM,   IR_OP_HAS_RESULT},
    [IR_MOVE]             = {"move",             IR_FIELD_VALUE, IR_FIELD_VALUE, IR_FIELD_VALUE, IR_OP_HAS_EFFECT},
    [IR_FILL]             = {"fill",             IR_FIELD_VALUE, IR_FIELD_VALUE, IR_FIELD_NONE,  IR_OP_HAS_EFFECT},
    [IR_PAUSE]            = {"pause",            IR_FIELD_NONE,  IR_FIELD_NONE,  IR_FIELD_NONE,  IR_OP_HAS_EFFECT},
    [IR_SQRT]             = {"sqrt",             IR_FIELD_VALUE, IR_FIELD_NONE,  IR_FIELD_NONE,  IR_OP_HAS_RESULT},
    [IR_X86]              = {"x86",              IR_FIELD_VALUE, IR_FIELD_VALUE, IR_FIELD_VALUE, IR_OP_HAS_EFFECT | IR_OP_HAS_RESULT},
    [IR_VECTOR_BROADCAST] = {"vector_broadcast", IR_FIELD_VALUE, IR_FIELD_NONE,  IR_FIELD_TYPE,  IR_OP_HAS_RESULT},
    [IR_VECTOR_PAIR]      = {"vector_pair",      IR_FIELD_VALUE, IR_FIELD_VALUE, IR_FIELD_NONE,  IR_OP_HAS_RESULT},
    [IR_ROTATE]           = {"rotate",           IR_FIELD_VALUE, IR_FIELD_VALUE, IR_FIELD_IMM,   IR_OP_HAS_RESULT},
    [IR_FLOAT_MIN]        = {"float_min",        IR_FIELD_VALUE, IR_FIELD_VALUE, IR_FIELD_NONE,  IR_OP_HAS_RESULT},
    [IR_FLOAT_MAX]        = {"float_max",        IR_FIELD_VALUE, IR_FIELD_VALUE, IR_FIELD_NONE,  IR_OP_HAS_RESULT},
    [IR_BYTE_SWAP]        = {"byte_swap",        IR_FIELD_VALUE, IR_FIELD_NONE,  IR_FIELD_IMM,   IR_OP_HAS_RESULT},
    [IR_CLZ]              = {"clz",              IR_FIELD_VALUE, IR_FIELD_NONE,  IR_FIELD_IMM,   IR_OP_HAS_RESULT},
    [IR_CTZ]              = {"ctz",              IR_FIELD_VALUE, IR_FIELD_NONE,  IR_FIELD_IMM,   IR_OP_HAS_RESULT},
    [IR_VECTOR_MASK]      = {"vector_mask",      IR_FIELD_VALUE, IR_FIELD_NONE,  IR_FIELD_IMM,   IR_OP_HAS_RESULT},
    [IR_BITCAST]          = {"bitcast",          IR_FIELD_VALUE, IR_FIELD_NONE,  IR_FIELD_NONE,  IR_OP_HAS_RESULT},
    [IR_SLOT_END]         = {"slot_end",         IR_FIELD_VALUE, IR_FIELD_NONE,  IR_FIELD_NONE,  IR_OP_HAS_EFFECT},
};

u64 ir_size(Ir_Type type) {
    u64 result = 8;
    if (type == IR_V128) result = 16;
    else if (type == IR_S8 || type == IR_U8) result = 1;
    else if (type == IR_S16 || type == IR_U16) result = 2;
    else if (type == IR_S32 || type == IR_U32 || type == IR_F32) result = 4;
    return result;
}

i64 ir_canonical(Ir_Type type, i64 value) {
    i64 result = value;
    switch (type) {
    case IR_S8: result = (i8)value; break;
    case IR_U8: result = (u8)value; break;
    case IR_S16: result = (i16)value; break;
    case IR_U16: result = (u16)value; break;
    case IR_S32: result = (i32)value; break;
    case IR_U32: result = (u32)value; break;
    default: break;
    }
    return result;
}

bool ir_fold_binary(Ir_Op op, Ir_Type type, u32 width, bool is_signed, i64 x, i64 y, i64 *result) {
    bool folded = true;
    switch (op) {
    case IR_ADD: *result = (i64)((u64)x + (u64)y); break;
    case IR_SUBTRACT: *result = (i64)((u64)x - (u64)y); break;
    case IR_MULTIPLY: *result = (i64)((u64)x * (u64)y); break;
    case IR_AND: *result = x & y; break;
    case IR_OR: *result = x | y; break;
    case IR_XOR: *result = x ^ y; break;
    case IR_SHIFT_LEFT:
    case IR_SHIFT_RIGHT: {
        u64 count = (u64)y;
        if (count >= width) *result = op == IR_SHIFT_RIGHT && is_signed ? (x < 0 ? -1 : 0) : 0;
        else if (op == IR_SHIFT_LEFT) *result = (i64)((u64)x << count);
        else if (is_signed) *result = x < 0 ? (i64)~(~(u64)x >> count) : (i64)((u64)x >> count);
        else *result = (i64)((u64)x >> count);
        break;
    }
    case IR_EQUAL: *result = x == y; break;
    case IR_NOT_EQUAL: *result = x != y; break;
    case IR_LESS: *result = is_signed ? x < y : (u64)x < (u64)y; break;
    case IR_LESS_EQUAL: *result = is_signed ? x <= y : (u64)x <= (u64)y; break;
    case IR_GREATER: *result = is_signed ? x > y : (u64)x > (u64)y; break;
    case IR_GREATER_EQUAL: *result = is_signed ? x >= y : (u64)x >= (u64)y; break;
    default: folded = false; break;
    }
    (void)type;
    return folded;
}

u32 ir_resolve(Ir *ir, u32 value) {
    while (value < ir->count && ir->ops[value] == IR_NOP && ir->replacements[value] != IR_NO_VALUE) {
        value = ir->replacements[value];
    }
    return value;
}

void ir_values_grow(Ir *ir, u32 extra) {
    if (ir->count + extra > ir->capacity) {
        u32 capacity = ir->capacity == 0 ? 32 : ir->capacity;
        while (capacity < ir->count + extra) capacity *= 2;
        Arena *a = ir->arena;
        u8 *ops = ARENA_PUSH_ARRAY_UNINITIALIZED(a, u8, capacity);
        u8 *types = ARENA_PUSH_ARRAY_UNINITIALIZED(a, u8, capacity);
        u8 *b2 = ARENA_PUSH_ARRAY_UNINITIALIZED(a, u8, capacity);
        u32 *va = ARENA_PUSH_ARRAY_UNINITIALIZED(a, u32, capacity);
        u32 *vb = ARENA_PUSH_ARRAY_UNINITIALIZED(a, u32, capacity);
        u32 *vc = ARENA_PUSH_ARRAY_UNINITIALIZED(a, u32, capacity);
        i64 *constants = ARENA_PUSH_ARRAY_UNINITIALIZED(a, i64, capacity);
        u32 *blocks = ARENA_PUSH_ARRAY_UNINITIALIZED(a, u32, capacity);
        u32 *replacements = ARENA_PUSH_ARRAY_UNINITIALIZED(a, u32, capacity);
        if (ir->count > 0) {
            memcpy(ops, ir->ops, ir->count);
            memcpy(types, ir->types, ir->count);
            memcpy(b2, ir->b2, ir->count);
            memcpy(va, ir->a, 4 * ir->count);
            memcpy(vb, ir->b, 4 * ir->count);
            memcpy(vc, ir->c, 4 * ir->count);
            memcpy(constants, ir->constants, 8 * ir->count);
            memcpy(blocks, ir->blocks, 4 * ir->count);
            memcpy(replacements, ir->replacements, 4 * ir->count);
        }
        ir->ops = ops;
        ir->types = types;
        ir->b2 = b2;
        ir->a = va;
        ir->b = vb;
        ir->c = vc;
        ir->constants = constants;
        ir->blocks = blocks;
        ir->replacements = replacements;
        ir->capacity = capacity;
    }
}

u32 ir_value_new(Ir *ir, Ir_Op op, Ir_Type type, u32 block) {
    ir_values_grow(ir, 1);
    u32 result = ir->count++;
    ir->ops[result] = (u8)op;
    ir->types[result] = (u8)type;
    ir->b2[result] = 0;
    ir->a[result] = IR_NO_VALUE;
    ir->b[result] = IR_NO_VALUE;
    ir->c[result] = IR_NO_VALUE;
    ir->constants[result] = 0;
    ir->blocks[result] = block;
    ir->replacements[result] = IR_NO_VALUE;
    return result;
}

u32 ir_constant_new(Ir *ir, Ir_Type type, i64 value) {
    u32 result = ir_value_new(ir, IR_CONSTANT, type, IR_NO_VALUE);
    ir->constants[result] = value;
    return result;
}

u32 ir_block_add(Ir *ir) {
    if (ir->block_count == ir->block_capacity) {
        u32 capacity = ir->block_capacity == 0 ? 16 : ir->block_capacity * 2;
        U32_Array *instructions = ARENA_PUSH_ARRAY_UNINITIALIZED(ir->arena, U32_Array, capacity);
        U32_Array *predecessors = ARENA_PUSH_ARRAY_UNINITIALIZED(ir->arena, U32_Array, capacity);
        if (ir->block_count > 0) {
            memcpy(instructions, ir->block_instructions, sizeof(U32_Array) * ir->block_count);
            memcpy(predecessors, ir->block_predecessors, sizeof(U32_Array) * ir->block_count);
        }
        ir->block_instructions = instructions;
        ir->block_predecessors = predecessors;
        ir->block_capacity = capacity;
    }
    u32 result = ir->block_count++;
    ir->block_instructions[result] = (U32_Array){0};
    ir->block_predecessors[result] = (U32_Array){0};
    return result;
}

u32 ir_list_add(Ir *ir, u32 count) {
    u32 result = ir->extra.count;
    u32_array_push(ir->arena, &ir->extra, count);
    for (u32 i = 0; i < count; i++) u32_array_push(ir->arena, &ir->extra, IR_NO_VALUE);
    return result;
}

void ir_insert_before(Ir *ir, u32 block, u32 place, u32 value) {
    U32_Array *list = &ir->block_instructions[block];
    u32_array_push(ir->arena, list, value);
    list = &ir->block_instructions[block];
    for (u32 k = list->count - 1; k > place; k--) list->items[k] = list->items[k - 1];
    list->items[place] = value;
}

void ir_nops_remove(Ir *ir) {
    for (u32 block = 0; block < ir->block_count; block++) {
        U32_Array *list = &ir->block_instructions[block];
        u32 kept = 0;
        for (u32 k = 0; k < list->count; k++) {
            if (ir->ops[list->items[k]] != IR_NOP) list->items[kept++] = list->items[k];
        }
        list->count = kept;
    }
}

void ir_resolve_operands(Ir *ir) {
    bool any_nop = false;
    for (u32 v = 0; v < ir->count; v++) {
        if (ir->ops[v] == IR_NOP) {
            any_nop = true;
            break;
        }
    }
    if (!any_nop) return;
    for (u32 v = 0; v < ir->count; v++) {
        const Ir_Op_Info *info = &ir_op_info[ir->ops[v]];
        if (info->a == IR_FIELD_VALUE && ir->a[v] != IR_NO_VALUE) ir->a[v] = ir_resolve(ir, ir->a[v]);
        if (info->b == IR_FIELD_VALUE && ir->b[v] != IR_NO_VALUE) ir->b[v] = ir_resolve(ir, ir->b[v]);
        if (info->c == IR_FIELD_VALUE && ir->c[v] != IR_NO_VALUE) ir->c[v] = ir_resolve(ir, ir->c[v]);
        if (info->c == IR_FIELD_LIST && ir->c[v] != IR_NO_VALUE) {
            u32 list = ir->c[v];
            for (u32 i = 0; i < ir->extra.items[list]; i++) {
                ir->extra.items[list + 1 + i] = ir_resolve(ir, ir->extra.items[list + 1 + i]);
            }
        }
    }
    ir_nops_remove(ir);
}

u32 ir_terminator(Ir *ir, u32 block) {
    U32_Array *list = &ir->block_instructions[block];
    u32 result = IR_NO_VALUE;
    if (list->count > 0) {
        u32 last = list->items[list->count - 1];
        if (ir_is_terminator((Ir_Op)ir->ops[last])) result = last;
    }
    return result;
}

u32 ir_successors(Ir *ir, u32 block, u32 out[2]) {
    u32 last = ir_terminator(ir, block);
    u32 count = 0;
    if (last != IR_NO_VALUE && ir->ops[last] == IR_JUMP) {
        out[count++] = ir->a[last];
    } else if (last != IR_NO_VALUE && ir->ops[last] == IR_BRANCH) {
        out[count++] = ir->b[last];
        if (ir->c[last] != ir->b[last]) out[count++] = ir->c[last];
    }
    return count;
}

bool ir_has_effect(Ir *ir, u32 v) {
    Ir_Op op = (Ir_Op)ir->ops[v];
    return (ir_op_info[op].flags & IR_OP_HAS_EFFECT) != 0 || (op == IR_LOAD && (ir->b2[v] & LOAD_VOLATILE) != 0);
}

void ir_access_of(Ir *ir, u32 v, Ir_Access *out) {
    Ir_Access result;
    Ir_Op op = (Ir_Op)ir->ops[v];
    result.base = ir_operand(ir, ir->a[v]);
    result.index = ir->c[v] == IR_NO_VALUE ? IR_NO_VALUE : ir_operand(ir, ir->c[v]);
    result.scale = ir->b2[v] >> ADDRESS_SCALE_SHIFT;
    result.displacement = ir->constants[v];
    if (result.index == IR_NO_VALUE && result.base < ir->count && ir->ops[result.base] == IR_ADD) {
        u32 a = ir_operand(ir, ir->a[result.base]);
        u32 b = ir_operand(ir, ir->b[result.base]);
        if (b < ir->count && ir->ops[b] == IR_CONSTANT) {
            result.base = a;
            result.displacement += ir->constants[b];
        }
    }
    if (op == IR_VECTOR_LOAD || op == IR_VECTOR_STORE) result.type = IR_V128;
    else result.type = op == IR_LOAD ? ir->types[v] : ir->types[ir_operand(ir, ir->b[v])];
    *out = result;
}

bool ir_access_same(const Ir_Access *x, const Ir_Access *y) {
    return x->base == y->base && x->index == y->index && x->scale == y->scale && x->displacement == y->displacement && x->type == y->type;
}

bool ir_access_apart(Ir *ir, const Ir_Access *x, const Ir_Access *y) {
    bool result = false;
    i64 x_width = (i64)ir_size((Ir_Type)x->type);
    i64 y_width = (i64)ir_size((Ir_Type)y->type);
    if (x->base == y->base && x->index == y->index && x->scale == y->scale) {
        result = x->displacement + x_width <= y->displacement || y->displacement + y_width <= x->displacement;
    } else if (x->base != y->base && x->base < ir->count && y->base < ir->count &&
               ir->ops[x->base] == IR_SLOT && ir->ops[y->base] == IR_SLOT) {
        result = true;
    }
    return result;
}
