// The passes of the release mode over the SSA IR of one procedure
// (src/md/infrastructure/compiler_architecture.md, "The optimisations"):
// the folding and the propagation of constants, the branches on constants,
// the blocks that no edge reaches, and the values that nothing uses.
#include "ir.h"

#define ROUNDS_MOST 8

static i64 canonical(Ir_Type type, i64 value) {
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

static bool is_float(Ir_Type type) {
    return type == IR_F32 || type == IR_F64;
}

static u32 operand(Ir *ir, u32 value) {
    return value == IR_NO_VALUE ? value : ir_resolve(ir, value);
}

static bool is_constant(Ir *ir, u32 value) {
    return value != IR_NO_VALUE && ir->ops[value] == IR_CONSTANT;
}

static void make_constant(Ir *ir, u32 v, i64 value) {
    ir->ops[v] = IR_CONSTANT;
    ir->constants[v] = canonical((Ir_Type)ir->types[v], value);
    ir->a[v] = IR_NO_VALUE;
    ir->b[v] = IR_NO_VALUE;
    ir->c[v] = IR_NO_VALUE;
}

// The value v stands for x from now on: its uses read x.
static void replace(Ir *ir, u32 v, u32 x) {
    ir->ops[v] = IR_NOP;
    ir->replacements[v] = x;
}

// The value of an integer operation on two constants, as the processor and
// the interpreter give it. false when it does not fold: a division.
static bool fold_binary(Ir_Op op, Ir_Type type, u32 width, bool is_signed, i64 x, i64 y, i64 *result) {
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

// The index of the block among the predecessors of the target, or count.
static u32 predecessor_index(Ir *ir, u32 target, u32 block) {
    U32_Array *predecessors = &ir->block_predecessors[target];
    u32 result = predecessors->count;
    for (u32 i = 0; i < predecessors->count && result == predecessors->count; i++) {
        if (predecessors->items[i] == block) result = i;
    }
    return result;
}

// The edge from the block to the target goes: the block leaves the
// predecessors of the target, and each phi of the target drops its operand.
static void edge_remove(Ir *ir, u32 block, u32 target) {
    U32_Array *predecessors = &ir->block_predecessors[target];
    u32 index = predecessor_index(ir, target, block);
    if (index < predecessors->count) {
        for (u32 i = index; i + 1 < predecessors->count; i++) predecessors->items[i] = predecessors->items[i + 1];
        predecessors->count--;
        U32_Array *list = &ir->block_instructions[target];
        for (u32 k = 0; k < list->count && ir->ops[list->items[k]] == IR_PHI; k++) {
            u32 operands = ir->c[list->items[k]];
            u32 count = ir->extra.items[operands];
            for (u32 i = index; i + 1 < count; i++) ir->extra.items[operands + 1 + i] = ir->extra.items[operands + 2 + i];
            ir->extra.items[operands] = count - 1;
        }
    }
}

static u32 terminator(Ir *ir, u32 block) {
    U32_Array *list = &ir->block_instructions[block];
    return list->count > 0 ? list->items[list->count - 1] : IR_NO_VALUE;
}

// One round of folding over the instructions of the blocks. Gives whether
// something changed.
static bool fold(Ir *ir) {
    bool changed = false;
    for (u32 block = 0; block < ir->block_count; block++) {
        U32_Array *list = &ir->block_instructions[block];
        for (u32 k = 0; k < list->count; k++) {
            u32 v = list->items[k];
            Ir_Op op = (Ir_Op)ir->ops[v];
            Ir_Type type = (Ir_Type)ir->types[v];
            bool is_signed = ir->b2[v] != 0;
            u32 a = (op == IR_CALL || op == IR_JUMP) ? IR_NO_VALUE : operand(ir, ir->a[v]);
            u32 b = (op == IR_BRANCH || op == IR_RESULT || op == IR_CALL || op == IR_RETURN || op == IR_JUMP) ? IR_NO_VALUE : operand(ir, ir->b[v]);
            bool floats = is_float(type) || (a != IR_NO_VALUE && is_float((Ir_Type)ir->types[a])) || (b != IR_NO_VALUE && is_float((Ir_Type)ir->types[b]));
            if (op >= IR_ADD && op <= IR_GREATER_EQUAL && op != IR_DIVIDE && op != IR_REMAINDER && op != IR_NEGATE && op != IR_NOT && !floats) {
                i64 value;
                if (is_constant(ir, a) && is_constant(ir, b) && fold_binary(op, type, ir->c[v], is_signed, ir->constants[a], ir->constants[b], &value)) {
                    make_constant(ir, v, value);
                    changed = true;
                } else if (is_constant(ir, b) && ir->types[a] == type) {
                    // The identities: x + 0, x - 0, x | 0, x ~ 0, x << 0, x >> 0, x * 1.
                    i64 y = ir->constants[b];
                    bool identity = (y == 0 && (op == IR_ADD || op == IR_SUBTRACT || op == IR_OR || op == IR_XOR || op == IR_SHIFT_LEFT || op == IR_SHIFT_RIGHT)) ||
                                    (y == 1 && op == IR_MULTIPLY);
                    if (identity) {
                        replace(ir, v, a);
                        changed = true;
                    } else if (y == 0 && (op == IR_MULTIPLY || op == IR_AND)) {
                        make_constant(ir, v, 0);
                        changed = true;
                    }
                }
            } else if ((op == IR_NEGATE || op == IR_NOT) && !floats && is_constant(ir, a)) {
                i64 x = ir->constants[a];
                make_constant(ir, v, op == IR_NEGATE ? (i64)(0 - (u64)x) : ~x);
                changed = true;
            } else if (op == IR_CONVERT && !floats && is_constant(ir, a)) {
                make_constant(ir, v, ir->constants[a]);
                changed = true;
            } else if (op == IR_SELECT && is_constant(ir, a)) {
                replace(ir, v, ir->constants[a] != 0 ? b : operand(ir, ir->c[v]));
                changed = true;
            } else if (op == IR_BOUNDS && is_constant(ir, a) && is_constant(ir, b) && (u64)ir->constants[a] < (u64)ir->constants[b]) {
                // A check that the constants prove.
                ir->ops[v] = IR_NOP;
                ir->replacements[v] = IR_NO_VALUE;
                changed = true;
            } else if (op == IR_BRANCH && is_constant(ir, a) && ir->b[v] != ir->c[v]) {
                // A branch on a constant: a jump, and the other edge goes.
                u32 taken = ir->constants[a] != 0 ? ir->b[v] : ir->c[v];
                u32 dropped = ir->constants[a] != 0 ? ir->c[v] : ir->b[v];
                edge_remove(ir, block, dropped);
                ir->ops[v] = IR_JUMP;
                ir->a[v] = taken;
                ir->b[v] = IR_NO_VALUE;
                ir->c[v] = IR_NO_VALUE;
                changed = true;
            } else if (op == IR_PHI) {
                // A phi whose operands are one value, or itself.
                u32 operands = ir->c[v];
                u32 same = IR_NO_VALUE;
                bool trivial = true;
                for (u32 i = 0; i < ir->extra.items[operands] && trivial; i++) {
                    u32 x = operand(ir, ir->extra.items[operands + 1 + i]);
                    if (x == v || x == same) continue;
                    if (same != IR_NO_VALUE) trivial = false;
                    same = x;
                }
                if (trivial && same != IR_NO_VALUE) {
                    replace(ir, v, same);
                    changed = true;
                }
            }
        }
    }
    return changed;
}

// The blocks that no edge from the entry reaches: their edges go, and their
// instructions with them.
static bool unreachable_remove(Ir *ir, Arena *scratch) {
    u8 *reached = ARENA_PUSH_ARRAY(scratch, u8, ir->block_count + 1);
    u32 *stack = ARENA_PUSH_ARRAY(scratch, u32, ir->block_count + 1);
    u32 depth = 0;
    reached[0] = 1;
    stack[depth++] = 0;
    while (depth > 0) {
        u32 block = stack[--depth];
        u32 last = terminator(ir, block);
        u32 targets[2] = {IR_NO_VALUE, IR_NO_VALUE};
        if (last != IR_NO_VALUE && ir->ops[last] == IR_JUMP) targets[0] = ir->a[last];
        if (last != IR_NO_VALUE && ir->ops[last] == IR_BRANCH) {
            targets[0] = ir->b[last];
            targets[1] = ir->c[last];
        }
        for (u32 i = 0; i < 2; i++) {
            if (targets[i] != IR_NO_VALUE && !reached[targets[i]]) {
                reached[targets[i]] = 1;
                stack[depth++] = targets[i];
            }
        }
    }
    bool changed = false;
    for (u32 block = 0; block < ir->block_count; block++) {
        if (reached[block] || ir->block_instructions[block].count == 0) continue;
        u32 last = terminator(ir, block);
        if (last != IR_NO_VALUE && ir->ops[last] == IR_JUMP) edge_remove(ir, block, ir->a[last]);
        if (last != IR_NO_VALUE && ir->ops[last] == IR_BRANCH) {
            edge_remove(ir, block, ir->b[last]);
            if (ir->c[last] != ir->b[last]) edge_remove(ir, block, ir->c[last]);
        }
        U32_Array *list = &ir->block_instructions[block];
        for (u32 k = 0; k < list->count; k++) {
            ir->ops[list->items[k]] = IR_NOP;
            ir->replacements[list->items[k]] = IR_NO_VALUE;
        }
        list->count = 0;
        ir->block_predecessors[block].count = 0;
        changed = true;
    }
    return changed;
}

// The operands of an instruction that are values.
static u32 operands_of(Ir *ir, u32 v, u32 *out, u32 most) {
    Ir_Op op = (Ir_Op)ir->ops[v];
    u32 count = 0;
    bool a_value = op != IR_CALL && op != IR_JUMP && op != IR_PARAMETER && op != IR_HOST;
    bool b_value = op != IR_BRANCH && op != IR_RESULT && op != IR_RETURN && op != IR_JUMP && op != IR_PARAMETER;
    if (a_value && ir->a[v] != IR_NO_VALUE && ir->a[v] < ir->count) out[count++] = operand(ir, ir->a[v]);
    if (b_value && ir->b[v] != IR_NO_VALUE && ir->b[v] < ir->count) out[count++] = operand(ir, ir->b[v]);
    if ((op == IR_SELECT || op == IR_ATOMIC) && ir->c[v] != IR_NO_VALUE) out[count++] = operand(ir, ir->c[v]);
    if (op == IR_PHI || op == IR_CALL || op == IR_RETURN || op == IR_CALL_INDIRECT || op == IR_SYSCALL || op == IR_HOST) {
        u32 list = ir->c[v];
        for (u32 i = 0; list != IR_NO_VALUE && i < ir->extra.items[list] && count < most; i++) out[count++] = operand(ir, ir->extra.items[list + 1 + i]);
    }
    return count;
}

// An instruction that a program sees even with no use of its value: a
// write, a call, a trap, a load (a volatile load is a load), a division
// that can trap.
static bool has_effect(Ir_Op op) {
    return op == IR_STORE || op == IR_CALL || op == IR_CALL_INDIRECT || op == IR_RETURN || op == IR_JUMP || op == IR_BRANCH ||
           op == IR_TRAP || op == IR_COPY || op == IR_ZERO || op == IR_BOUNDS || op == IR_ATOMIC || op == IR_FENCE ||
           op == IR_SYSCALL || op == IR_HOST || op == IR_SET_CONTEXT || op == IR_BREAKPOINT || op == IR_CYCLES || op == IR_CPUID ||
           op == IR_LOAD || op == IR_DIVIDE || op == IR_REMAINDER || op == IR_PARAMETER;
}

// The values that nothing uses go, from the instructions with an effect back.
static void dead_remove(Ir *ir, Arena *scratch) {
    u8 *live = ARENA_PUSH_ARRAY(scratch, u8, ir->count + 1);
    u32 *work = ARENA_PUSH_ARRAY(scratch, u32, ir->count + 1);
    u32 work_count = 0;
    for (u32 block = 0; block < ir->block_count; block++) {
        U32_Array *list = &ir->block_instructions[block];
        for (u32 k = 0; k < list->count; k++) {
            u32 v = list->items[k];
            if (has_effect((Ir_Op)ir->ops[v]) && !live[v]) {
                live[v] = 1;
                work[work_count++] = v;
            }
        }
    }
    u32 operands[512];
    while (work_count > 0) {
        u32 v = work[--work_count];
        u32 count = operands_of(ir, v, operands, 512);
        for (u32 i = 0; i < count; i++) {
            u32 x = operands[i];
            if (x < ir->count && !live[x]) {
                live[x] = 1;
                work[work_count++] = x;
            }
        }
    }
    for (u32 block = 0; block < ir->block_count; block++) {
        U32_Array *list = &ir->block_instructions[block];
        u32 kept = 0;
        for (u32 k = 0; k < list->count; k++) {
            u32 v = list->items[k];
            if (live[v]) list->items[kept++] = v;
        }
        list->count = kept;
    }
}

void optimize(Ir *ir) {
    Temp scratch = scratch_begin(&ir->arena, 1);
    bool changed = true;
    for (u32 round = 0; round < ROUNDS_MOST && changed; round++) {
        changed = fold(ir);
        if (unreachable_remove(ir, scratch.arena)) changed = true;
        // The values that a round made NOP leave their blocks.
        for (u32 block = 0; block < ir->block_count; block++) {
            U32_Array *list = &ir->block_instructions[block];
            u32 kept = 0;
            for (u32 k = 0; k < list->count; k++) {
                if (ir->ops[list->items[k]] != IR_NOP) list->items[kept++] = list->items[k];
            }
            list->count = kept;
        }
    }
    dead_remove(ir, scratch.arena);
    ir_resolve_operands(ir);
    scratch_end(scratch);
}
