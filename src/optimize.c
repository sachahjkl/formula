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
        // The phis lead their block; a phi that a pass made NOP may sit among them.
        for (u32 k = 0; k < list->count && (ir->ops[list->items[k]] == IR_PHI || ir->ops[list->items[k]] == IR_NOP); k++) {
            if (ir->ops[list->items[k]] != IR_PHI) continue;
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
            } else if (op == IR_MULTIPLY_HIGH && is_constant(ir, a) && is_constant(ir, b)) {
                make_constant(ir, v, (i64)int128_multiply(int128_from_u64((u64)ir->constants[a]), int128_from_u64((u64)ir->constants[b])).high);
                changed = true;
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

// A block that ends with a jump to a block that has no other predecessor
// takes the instructions of that block: the jump goes, and the phis of the
// target, which have one operand, become that operand. Inlining leaves such
// chains at each call.
static bool blocks_merge(Ir *ir) {
    bool changed = false;
    for (u32 block = 0; block < ir->block_count; block++) {
        bool merged = true;
        while (merged) {
            merged = false;
            U32_Array *list = &ir->block_instructions[block];
            u32 last = terminator(ir, block);
            if (last == IR_NO_VALUE || ir->ops[last] != IR_JUMP) continue;
            u32 target = ir->a[last];
            if (target == block || target == 0 || ir->block_predecessors[target].count != 1) continue;
            U32_Array *moved = &ir->block_instructions[target];
            list->count--;
            for (u32 k = 0; k < moved->count; k++) {
                u32 v = moved->items[k];
                if (ir->ops[v] == IR_PHI) {
                    replace(ir, v, operand(ir, ir->extra.items[ir->c[v] + 1]));
                } else if (ir->ops[v] != IR_NOP) {
                    ir->blocks[v] = block;
                    u32_array_push(ir->arena, list, v);
                    list = &ir->block_instructions[block];
                }
            }
            moved->count = 0;
            ir->block_predecessors[target].count = 0;
            // The successors of the target now come from the block.
            u32 end = terminator(ir, block);
            u32 successors[2] = {IR_NO_VALUE, IR_NO_VALUE};
            if (end != IR_NO_VALUE && ir->ops[end] == IR_JUMP) successors[0] = ir->a[end];
            if (end != IR_NO_VALUE && ir->ops[end] == IR_BRANCH) {
                successors[0] = ir->b[end];
                successors[1] = ir->c[end] != ir->b[end] ? ir->c[end] : IR_NO_VALUE;
            }
            for (u32 i = 0; i < 2; i++) {
                if (successors[i] == IR_NO_VALUE) continue;
                U32_Array *predecessors = &ir->block_predecessors[successors[i]];
                for (u32 p = 0; p < predecessors->count; p++) {
                    if (predecessors->items[p] == target) predecessors->items[p] = block;
                }
            }
            merged = true;
            changed = true;
        }
    }
    return changed;
}

#define ARM_SIZE_MOST 4

static u32 value_append(Ir *ir, Ir_Op op, Ir_Type type, u32 block);

// An instruction that can run on a path where the source did not run it:
// no effect, no trap, no read of memory.
static bool speculable(Ir_Op op) {
    return (op >= IR_ADD && op <= IR_GREATER_EQUAL && op != IR_DIVIDE && op != IR_REMAINDER) || op == IR_NEGATE || op == IR_NOT ||
           op == IR_CONVERT || op == IR_SELECT || op == IR_MULTIPLY_HIGH || op == IR_CONSTANT || op == IR_DATA || op == IR_PROCEDURE;
}

// The join that one side of a branch from the block reaches: the side itself,
// or the target of a side that only the block enters and that holds a few
// speculable instructions and a jump. IR_NO_VALUE when neither.
static u32 arm_join(Ir *ir, u32 block, u32 side, bool *is_arm) {
    u32 result = side;
    *is_arm = false;
    U32_Array *list = &ir->block_instructions[side];
    u32 last = terminator(ir, side);
    bool small = list->count >= 1 && list->count <= ARM_SIZE_MOST + 1 && last != IR_NO_VALUE && ir->ops[last] == IR_JUMP &&
                 ir->block_predecessors[side].count == 1 && ir->block_predecessors[side].items[0] == block && side != 0;
    if (small) {
        for (u32 k = 0; k + 1 < list->count && small; k++) {
            if (!speculable((Ir_Op)ir->ops[list->items[k]])) small = false;
        }
    }
    if (small) {
        result = ir->a[last];
        *is_arm = true;
    }
    return result;
}

// If-conversion: a branch whose two sides meet at one join with no other
// work than a few speculable instructions becomes a select for each phi of
// the join, and a jump. Inlined comparisons (min, max, clamp) are the
// common case; the cmov of a select costs less than a branch it mispredicts.
static bool branches_convert(Ir *ir) {
    bool changed = false;
    for (u32 block = 0; block < ir->block_count; block++) {
        u32 last = terminator(ir, block);
        if (last == IR_NO_VALUE || ir->ops[last] != IR_BRANCH || ir->b[last] == ir->c[last]) continue;
        u32 condition = operand(ir, ir->a[last]);
        u32 sides[2] = {ir->b[last], ir->c[last]};
        bool arms[2];
        u32 join = arm_join(ir, block, sides[0], &arms[0]);
        u32 other = arm_join(ir, block, sides[1], &arms[1]);
        // A side that is not an arm is the join itself: a triangle.
        if (join != other || join == block || (!arms[0] && !arms[1])) continue;
        // The block that enters the join on each side.
        u32 from[2] = {arms[0] ? sides[0] : block, arms[1] ? sides[1] : block};
        u32 index[2] = {predecessor_index(ir, join, from[0]), predecessor_index(ir, join, from[1])};
        U32_Array *phis = &ir->block_instructions[join];
        bool integers = index[0] < ir->block_predecessors[join].count && index[1] < ir->block_predecessors[join].count;
        for (u32 k = 0; k < phis->count && integers && ir->ops[phis->items[k]] == IR_PHI; k++) {
            if (is_float((Ir_Type)ir->types[phis->items[k]])) integers = false;
        }
        if (!integers) continue;
        // The instructions of the arms move before the branch, then a select
        // for each phi, then the branch becomes a jump to the join.
        U32_Array *list = &ir->block_instructions[block];
        list->count--;
        for (u32 s = 0; s < 2; s++) {
            if (!arms[s]) continue;
            U32_Array *arm = &ir->block_instructions[sides[s]];
            for (u32 k = 0; k + 1 < arm->count; k++) {
                ir->blocks[arm->items[k]] = block;
                u32_array_push(ir->arena, list, arm->items[k]);
                list = &ir->block_instructions[block];
            }
        }
        u32 phi_count = 0;
        while (phi_count < phis->count && ir->ops[phis->items[phi_count]] == IR_PHI) phi_count++;
        u32 first_select = ir->count;
        for (u32 k = 0; k < phi_count; k++) {
            u32 phi = ir->block_instructions[join].items[k];
            u32 operands = ir->c[phi];
            u32 select = value_append(ir, IR_SELECT, (Ir_Type)ir->types[phi], block);
            ir->a[select] = condition;
            ir->b[select] = operand(ir, ir->extra.items[operands + 1 + index[0]]);
            ir->c[select] = operand(ir, ir->extra.items[operands + 1 + index[1]]);
            u32_array_push(ir->arena, &ir->block_instructions[block], select);
        }
        ir->ops[last] = IR_JUMP;
        ir->a[last] = join;
        ir->b[last] = IR_NO_VALUE;
        ir->c[last] = IR_NO_VALUE;
        u32_array_push(ir->arena, &ir->block_instructions[block], last);
        // The edges of the sides leave the join, then the edge of the block
        // comes with the select as the operand of each phi. Removing an edge
        // shortens the lists in place, so the new operand fits.
        edge_remove(ir, from[0], join);
        if (from[1] != from[0]) edge_remove(ir, from[1], join);
        u32_array_push(ir->arena, &ir->block_predecessors[join], block);
        for (u32 k = 0; k < phi_count; k++) {
            u32 operands = ir->c[ir->block_instructions[join].items[k]];
            u32 count = ir->extra.items[operands];
            ir->extra.items[operands + 1 + count] = first_select + k;
            ir->extra.items[operands] = count + 1;
        }
        for (u32 s = 0; s < 2; s++) {
            if (!arms[s]) continue;
            ir->block_instructions[sides[s]].count = 0;
            ir->block_predecessors[sides[s]].count = 0;
        }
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
    if ((op == IR_SELECT || op == IR_ATOMIC || op == IR_VECTOR || op == IR_MOVE || op == IR_X86) && ir->c[v] != IR_NO_VALUE) out[count++] = operand(ir, ir->c[v]);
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
           op == IR_SYSCALL || op == IR_HOST || op == IR_SET_CONTEXT || op == IR_BREAKPOINT || op == IR_CYCLES || op == IR_CPUID || op == IR_XGETBV || op == IR_RDRAND || op == IR_RDSEED ||
           op == IR_LOAD || op == IR_DIVIDE || op == IR_REMAINDER || op == IR_PARAMETER || op == IR_VECTOR ||
           op == IR_VECTOR_LOAD || op == IR_VECTOR_STORE || op == IR_MOVE || op == IR_FILL || op == IR_PAUSE || op == IR_X86;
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

// Scalar replacement: a stack slot whose uses are loads, stores and zeroings
// at constant offsets, each offset with one type, becomes SSA values: one
// variable for each offset, with phis where the edges join (Braun et al.).

#define FIELDS_MOST 16

typedef struct Promotion {
    Ir *ir;
    u32 slot;
    u32 field_count;
    u64 offsets[FIELDS_MOST];
    u8 types[FIELDS_MOST];
    u32 *entry;     // for each field and block: the value at the entry + 1, or 0
    u32 *end;       // for each field and block: the value at the end + 1, or 0
    u8 *ending;     // whether the block writes the field
    Arena *arena;
} Promotion;

static u32 value_append(Ir *ir, Ir_Op op, Ir_Type type, u32 block) {
    if (ir->count == ir->capacity) {
        u32 capacity = ir->capacity * 2 + 16;
        Arena *a = ir->arena;
        u8 *ops = ARENA_PUSH_ARRAY_UNINITIALIZED(a, u8, capacity); memcpy(ops, ir->ops, ir->count); ir->ops = ops;
        u8 *types = ARENA_PUSH_ARRAY_UNINITIALIZED(a, u8, capacity); memcpy(types, ir->types, ir->count); ir->types = types;
        u8 *b2 = ARENA_PUSH_ARRAY_UNINITIALIZED(a, u8, capacity); memcpy(b2, ir->b2, ir->count); ir->b2 = b2;
        u32 *va = ARENA_PUSH_ARRAY_UNINITIALIZED(a, u32, capacity); memcpy(va, ir->a, 4 * ir->count); ir->a = va;
        u32 *vb = ARENA_PUSH_ARRAY_UNINITIALIZED(a, u32, capacity); memcpy(vb, ir->b, 4 * ir->count); ir->b = vb;
        u32 *vc = ARENA_PUSH_ARRAY_UNINITIALIZED(a, u32, capacity); memcpy(vc, ir->c, 4 * ir->count); ir->c = vc;
        i64 *constants = ARENA_PUSH_ARRAY_UNINITIALIZED(a, i64, capacity); memcpy(constants, ir->constants, 8 * ir->count); ir->constants = constants;
        u32 *blocks = ARENA_PUSH_ARRAY_UNINITIALIZED(a, u32, capacity); memcpy(blocks, ir->blocks, 4 * ir->count); ir->blocks = blocks;
        u32 *replacements = ARENA_PUSH_ARRAY_UNINITIALIZED(a, u32, capacity); memcpy(replacements, ir->replacements, 4 * ir->count); ir->replacements = replacements;
        ir->capacity = capacity;
    }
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

// The offset of an address from the slot: the slot itself, or slot + constant.
static bool slot_offset(Ir *ir, u32 slot, u32 address, u64 *offset) {
    bool result = false;
    address = operand(ir, address);
    if (address == slot) {
        *offset = 0;
        result = true;
    } else if (address != IR_NO_VALUE && ir->ops[address] == IR_ADD) {
        u32 x = operand(ir, ir->a[address]);
        u32 y = operand(ir, ir->b[address]);
        if (x == slot && is_constant(ir, y)) {
            *offset = (u64)ir->constants[y];
            result = true;
        }
    }
    return result;
}

static u64 ir_size(Ir_Type type) {
    return type == IR_V128 ? 16 : type == IR_S8 || type == IR_U8 ? 1 : type == IR_S16 || type == IR_U16 ? 2 : type == IR_S32 || type == IR_U32 || type == IR_F32 ? 4 : 8;
}

// The fields of a slot that can become values, or false when an address
// of it escapes or two accesses overlap with two shapes.
static bool promotable(Ir *ir, u32 slot, Promotion *p) {
    bool result = true;
    p->field_count = 0;
    u32 operands[512];
    for (u32 block = 0; block < ir->block_count && result; block++) {
        U32_Array *list = &ir->block_instructions[block];
        for (u32 k = 0; k < list->count && result; k++) {
            u32 v = list->items[k];
            Ir_Op op = (Ir_Op)ir->ops[v];
            u64 offset;
            bool address_of_slot = op == IR_ADD && operand(ir, ir->a[v]) == slot && is_constant(ir, operand(ir, ir->b[v]));
            if (address_of_slot) continue;
            if ((op == IR_LOAD || op == IR_STORE || op == IR_VECTOR_LOAD || op == IR_VECTOR_STORE) && slot_offset(ir, slot, ir->a[v], &offset)) {
                bool reads = op == IR_LOAD || op == IR_VECTOR_LOAD;
                Ir_Type type = reads ? (Ir_Type)ir->types[v] : (Ir_Type)ir->types[operand(ir, ir->b[v])];
                if (!reads && (operand(ir, ir->b[v]) == slot)) result = false;
                u32 found = FIELDS_MOST;
                for (u32 f = 0; f < p->field_count && result; f++) {
                    bool overlap = offset < p->offsets[f] + ir_size((Ir_Type)p->types[f]) && p->offsets[f] < offset + ir_size(type);
                    if (p->offsets[f] == offset && p->types[f] == type) found = f;
                    else if (overlap) result = false;
                }
                if (result && found == FIELDS_MOST) {
                    if (p->field_count == FIELDS_MOST) {
                        result = false;
                    } else {
                        p->offsets[p->field_count] = offset;
                        p->types[p->field_count] = (u8)type;
                        p->field_count++;
                    }
                }
                // The stored value may not be an address of the slot.
                if (!reads) {
                    u64 ignored;
                    if (slot_offset(ir, slot, ir->b[v], &ignored)) result = false;
                }
                continue;
            }
            if (op == IR_ZERO && operand(ir, ir->a[v]) == slot && ir->c[v] == ir->a[slot]) continue;
            // Any other use of the slot or of an address in it: it escapes.
            u32 count = operands_of(ir, v, operands, 512);
            for (u32 i = 0; i < count && result; i++) {
                u64 ignored;
                if (slot_offset(ir, slot, operands[i], &ignored)) result = false;
            }
        }
    }
    return result && p->field_count > 0;
}

static u32 promotion_entry(Promotion *p, u32 field, u32 block);

static u32 promotion_end(Promotion *p, u32 field, u32 block) {
    u32 at = field * p->ir->block_count + block;
    return p->end[at] != 0 ? p->end[at] - 1 : promotion_entry(p, field, block);
}

static u32 promotion_entry(Promotion *p, u32 field, u32 block) {
    Ir *ir = p->ir;
    u32 at = field * ir->block_count + block;
    u32 result;
    if (p->entry[at] != 0) {
        result = p->entry[at] - 1;
    } else {
        U32_Array *predecessors = &ir->block_predecessors[block];
        if (predecessors->count == 0) {
            // No write before: zero, which the bytes of a fresh slot do not promise
            // and no program may read.
            result = value_append(ir, IR_CONSTANT, (Ir_Type)p->types[field], block);
            p->entry[at] = result + 1;
        } else if (predecessors->count == 1) {
            result = promotion_end(p, field, predecessors->items[0]);
            p->entry[at] = result + 1;
        } else {
            // A phi first, so a loop that reads its own field finds it.
            u32 phi = value_append(ir, IR_PHI, (Ir_Type)p->types[field], block);
            p->entry[at] = phi + 1;
            u32 count = predecessors->count;
            u32 list = ir->extra.count;
            u32_array_push(ir->arena, &ir->extra, count);
            for (u32 i = 0; i < count; i++) u32_array_push(ir->arena, &ir->extra, IR_NO_VALUE);
            ir->c[phi] = list;
            for (u32 i = 0; i < count; i++) {
                u32 value = promotion_end(p, field, ir->block_predecessors[block].items[i]);
                ir->extra.items[list + 1 + i] = value;
            }
            U32_Array *phis = &ir->block_instructions[block];
            u32_array_push(ir->arena, phis, phi);
            for (u32 k = phis->count - 1; k > 0; k--) phis->items[k] = phis->items[k - 1];
            phis->items[0] = phi;
            result = phi;
        }
    }
    return result;
}

static u32 field_of(Promotion *p, u64 offset, Ir_Type type) {
    u32 result = FIELDS_MOST;
    for (u32 f = 0; f < p->field_count; f++) {
        if (p->offsets[f] == offset && p->types[f] == type) result = f;
    }
    return result;
}

static bool promote(Ir *ir, u32 slot, Arena *scratch) {
    Promotion p = {0};
    p.ir = ir;
    p.slot = slot;
    p.arena = scratch;
    bool result = promotable(ir, slot, &p);
    if (result) {
        u32 cells = p.field_count * ir->block_count;
        p.entry = ARENA_PUSH_ARRAY(scratch, u32, cells + 1);
        p.end = ARENA_PUSH_ARRAY(scratch, u32, cells + 1);
        // The value of each field at the end of each block that writes it.
        for (u32 block = 0; block < ir->block_count; block++) {
            U32_Array *list = &ir->block_instructions[block];
            for (u32 k = 0; k < list->count; k++) {
                u32 v = list->items[k];
                Ir_Op op = (Ir_Op)ir->ops[v];
                u64 offset;
                if ((op == IR_STORE || op == IR_VECTOR_STORE) && slot_offset(ir, slot, ir->a[v], &offset)) {
                    u32 value = operand(ir, ir->b[v]);
                    u32 f = field_of(&p, offset, (Ir_Type)ir->types[value]);
                    p.end[f * ir->block_count + block] = value + 1;
                } else if (op == IR_ZERO && operand(ir, ir->a[v]) == slot) {
                    for (u32 f = 0; f < p.field_count; f++) {
                        u32 zero = value_append(ir, IR_CONSTANT, (Ir_Type)p.types[f], block);
                        p.end[f * ir->block_count + block] = zero + 1;
                    }
                }
            }
        }
        // Each load reads the value of its field at its place.
        u32 *current = ARENA_PUSH_ARRAY(scratch, u32, p.field_count + 1);
        for (u32 block = 0; block < ir->block_count; block++) {
            for (u32 f = 0; f < p.field_count; f++) current[f] = IR_NO_VALUE;
            U32_Array *list = &ir->block_instructions[block];
            for (u32 k = 0; k < list->count; k++) {
                u32 v = list->items[k];
                Ir_Op op = (Ir_Op)ir->ops[v];
                u64 offset;
                if ((op == IR_STORE || op == IR_VECTOR_STORE) && slot_offset(ir, slot, ir->a[v], &offset)) {
                    u32 value = operand(ir, ir->b[v]);
                    current[field_of(&p, offset, (Ir_Type)ir->types[value])] = value;
                    ir->ops[v] = IR_NOP;
                } else if (op == IR_ZERO && operand(ir, ir->a[v]) == slot) {
                    for (u32 f = 0; f < p.field_count; f++) current[f] = p.end[f * ir->block_count + block] - 1;
                    ir->ops[v] = IR_NOP;
                } else if ((op == IR_LOAD || op == IR_VECTOR_LOAD) && slot_offset(ir, slot, ir->a[v], &offset)) {
                    u32 f = field_of(&p, offset, (Ir_Type)ir->types[v]);
                    u32 value = current[f] != IR_NO_VALUE ? current[f] : promotion_entry(&p, f, block);
                    // The list may have grown with phis: find the load again.
                    list = &ir->block_instructions[block];
                    replace(ir, v, value);
                }
            }
        }
        // The last value of a block that writes after its zeroing stays its end.
        ir->replacements[slot] = IR_NO_VALUE;
    }
    return result;
}

// A copy from a slot that only its block wrote before it, and that nothing
// else reads: the copy becomes the same writes to its target. A compound
// literal copied into a variable is the common case.
static void copy_forward(Ir *ir, Arena *scratch) {
    u32 operands[512];
    for (u32 block = 0; block < ir->block_count; block++) {
        U32_Array *list = &ir->block_instructions[block];
        for (u32 k = 0; k < list->count; k++) {
            u32 copy = list->items[k];
            if (ir->ops[copy] != IR_COPY) continue;
            u32 target = operand(ir, ir->a[copy]);
            u32 source = operand(ir, ir->b[copy]);
            if (ir->ops[source] != IR_SLOT || ir->c[copy] != ir->a[source] || target == source) continue;
            // The uses of the source: writes in this block before the copy, and the copy.
            bool alone = true;
            for (u32 b = 0; b < ir->block_count && alone; b++) {
                U32_Array *other = &ir->block_instructions[b];
                for (u32 j = 0; j < other->count && alone; j++) {
                    u32 v = other->items[j];
                    if (v == copy) continue;
                    Ir_Op op = (Ir_Op)ir->ops[v];
                    u64 offset;
                    bool write = (op == IR_STORE && slot_offset(ir, source, ir->a[v], &offset)) || (op == IR_ZERO && operand(ir, ir->a[v]) == source);
                    bool address = op == IR_ADD && operand(ir, ir->a[v]) == source && is_constant(ir, operand(ir, ir->b[v]));
                    if (address) continue;
                    if (write) {
                        if (b != block || j > k) alone = false;
                        if (op == IR_STORE && slot_offset(ir, source, ir->b[v], &offset)) alone = false;
                        continue;
                    }
                    u32 count = operands_of(ir, v, operands, 512);
                    for (u32 i = 0; i < count && alone; i++) {
                        if (slot_offset(ir, source, operands[i], &offset)) alone = false;
                    }
                }
            }
            if (!alone) continue;
            // The writes again, in their order, to the target.
            Temp temp = temp_begin(scratch);
            u32 *rebuilt = ARENA_PUSH_ARRAY(scratch, u32, list->count * 3 + 8);
            u32 count = 0;
            for (u32 j = 0; j < k; j++) rebuilt[count++] = list->items[j];
            for (u32 j = 0; j < k; j++) {
                u32 v = list->items[j];
                Ir_Op op = (Ir_Op)ir->ops[v];
                u64 offset;
                if (op == IR_ZERO && operand(ir, ir->a[v]) == source) {
                    u32 zero = value_append(ir, IR_ZERO, IR_VOID, block);
                    ir->a[zero] = target;
                    ir->c[zero] = ir->c[copy];
                    rebuilt[count++] = zero;
                } else if (op == IR_STORE && slot_offset(ir, source, ir->a[v], &offset)) {
                    u32 at = target;
                    if (offset != 0) {
                        u32 step = value_append(ir, IR_CONSTANT, IR_64, block);
                        ir->constants[step] = (i64)offset;
                        at = value_append(ir, IR_ADD, IR_64, block);
                        ir->a[at] = target;
                        ir->b[at] = step;
                        rebuilt[count++] = at;
                    }
                    u32 store = value_append(ir, IR_STORE, IR_VOID, block);
                    ir->a[store] = at;
                    ir->b[store] = operand(ir, ir->b[v]);
                    rebuilt[count++] = store;
                }
            }
            u32 rebuilt_copy = count;
            for (u32 j = k + 1; j < list->count; j++) rebuilt[count++] = list->items[j];
            ir->ops[copy] = IR_NOP;
            list = &ir->block_instructions[block];
            list->count = 0;
            for (u32 j = 0; j < count; j++) u32_array_push(ir->arena, list, rebuilt[j]);
            k = rebuilt_copy - 1;
            temp_end(temp);
        }
    }
}

static void scalar_replace(Ir *ir, Arena *scratch) {
    copy_forward(ir, scratch);
    u32 count = ir->count;
    for (u32 v = 0; v < count; v++) {
        if (ir->ops[v] == IR_SLOT) promote(ir, v, scratch);
    }
}

// The values that a pass made NOP leave their blocks, so the phis of a
// block are its first instructions again.
static void nops_remove(Ir *ir) {
    for (u32 block = 0; block < ir->block_count; block++) {
        U32_Array *list = &ir->block_instructions[block];
        u32 kept = 0;
        for (u32 k = 0; k < list->count; k++) {
            if (ir->ops[list->items[k]] != IR_NOP) list->items[kept++] = list->items[k];
        }
        list->count = kept;
    }
}

void optimize(Ir *ir) {
    Temp scratch = scratch_begin(&ir->arena, 1);
    // The addresses of fields and lanes fold to slot + constant first, so
    // that the promotions see them.
    bool folded = true;
    for (u32 round = 0; round < ROUNDS_MOST && folded; round++) {
        folded = fold(ir);
        nops_remove(ir);
    }
    vectors_promote(ir);
    scalar_replace(ir, scratch.arena);
    bool changed = true;
    for (u32 round = 0; round < ROUNDS_MOST && changed; round++) {
        changed = fold(ir);
        if (unreachable_remove(ir, scratch.arena)) changed = true;
        nops_remove(ir);
        if (branches_convert(ir)) changed = true;
        if (blocks_merge(ir)) changed = true;
        nops_remove(ir);
    }
    dead_remove(ir, scratch.arena);
    ir_resolve_operands(ir);
    scratch_end(scratch);
}

#define HOIST_BLOCKS_MOST 4096

// At most this many copies: each one holds a register over the whole loop,
// and past the registers the values of the loop would spill.
#define HOIST_FLOATS_MOST 6
#define HOIST_INTEGERS_MOST 4

static bool hoist_wanted(Ir *ir, u32 value) {
    bool result = false;
    if (value != IR_NO_VALUE && value < ir->count && ir->ops[value] == IR_CONSTANT) {
        i64 x = ir->constants[value];
        if (is_float((Ir_Type)ir->types[value])) result = x != 0;
        else result = x < (i64)-2147483647 - 1 || x > (i64)2147483647;
    }
    return result;
}

// The operand through its copy, made once in the entry.
static u32 hoisted(Ir *ir, u32 value, u32 *copies, const u8 *chosen) {
    u32 result = value;
    if (hoist_wanted(ir, value) && chosen[value]) {
        if (copies[value] == IR_NO_VALUE) {
            U32_Array *entry = &ir->block_instructions[0];
            u32 copy = value_append(ir, IR_CONVERT, (Ir_Type)ir->types[value], 0);
            ir->a[copy] = value;
            // Before the terminator of the entry.
            u32_array_push(ir->arena, entry, copy);
            entry = &ir->block_instructions[0];
            u32 last = entry->items[entry->count - 2];
            entry->items[entry->count - 2] = copy;
            entry->items[entry->count - 1] = last;
            copies[value] = copy;
        }
        result = copies[value];
    }
    return result;
}

void constants_hoist(Ir *ir) {
    u32 blocks = ir->block_count;
    bool fits = blocks > 1 && blocks <= HOIST_BLOCKS_MOST && ir->block_instructions[0].count > 0 && ir->block_predecessors[0].count == 0;
    if (fits) {
        Temp scratch = scratch_begin(&ir->arena, 1);
        // The blocks on a cycle: each one that reaches itself.
        u8 *cyclic = ARENA_PUSH_ARRAY(scratch.arena, u8, blocks);
        u8 *seen = ARENA_PUSH_ARRAY(scratch.arena, u8, blocks);
        u32 *stack = ARENA_PUSH_ARRAY(scratch.arena, u32, blocks + 1);
        bool any = false;
        for (u32 b = 0; b < blocks; b++) {
            if (ir->block_instructions[b].count == 0) continue;
            for (u32 i = 0; i < blocks; i++) seen[i] = 0;
            u32 depth = 0;
            stack[depth++] = b;
            bool again = false;
            while (depth > 0 && !again) {
                u32 at = stack[--depth];
                u32 last = terminator(ir, at);
                u32 targets[2] = {IR_NO_VALUE, IR_NO_VALUE};
                if (last != IR_NO_VALUE && ir->ops[last] == IR_JUMP) targets[0] = ir->a[last];
                if (last != IR_NO_VALUE && ir->ops[last] == IR_BRANCH) {
                    targets[0] = ir->b[last];
                    targets[1] = ir->c[last];
                }
                for (u32 t = 0; t < 2; t++) {
                    u32 target = targets[t];
                    if (target == IR_NO_VALUE) continue;
                    if (target == b) again = true;
                    if (!seen[target]) {
                        seen[target] = 1;
                        stack[depth++] = target;
                    }
                }
            }
            cyclic[b] = again;
            if (again) any = true;
        }
        if (any && !cyclic[0]) {
            u32 *copies = ARENA_PUSH_ARRAY_UNINITIALIZED(scratch.arena, u32, ir->count + 1);
            for (u32 i = 0; i <= ir->count; i++) copies[i] = IR_NO_VALUE;
            u32 original = ir->count;
            // The constants that the loops read most: their reads, then the most of each class.
            u32 *reads = ARENA_PUSH_ARRAY(scratch.arena, u32, original + 1);
            u32 operand_list[512];
            for (u32 b = 0; b < blocks; b++) {
                if (!cyclic[b]) continue;
                U32_Array *list = &ir->block_instructions[b];
                for (u32 k = 0; k < list->count; k++) {
                    u32 count = operands_of(ir, list->items[k], operand_list, 512);
                    for (u32 i = 0; i < count; i++) {
                        if (operand_list[i] < original && hoist_wanted(ir, operand_list[i])) reads[operand_list[i]]++;
                    }
                }
            }
            u8 *chosen = ARENA_PUSH_ARRAY(scratch.arena, u8, original + 1);
            for (u32 floats = 0; floats < 2; floats++) {
                u32 most = floats ? HOIST_FLOATS_MOST : HOIST_INTEGERS_MOST;
                for (u32 n = 0; n < most; n++) {
                    // The next one: the most reads, the first value on a tie.
                    u32 best = IR_NO_VALUE;
                    for (u32 x = 0; x < original; x++) {
                        bool kind = is_float((Ir_Type)ir->types[x]) == (floats != 0);
                        if (reads[x] > 0 && !chosen[x] && kind && (best == IR_NO_VALUE || reads[x] > reads[best])) best = x;
                    }
                    if (best != IR_NO_VALUE) chosen[best] = 1;
                }
            }
            for (u32 b = 0; b < blocks; b++) {
                if (!cyclic[b]) continue;
                U32_Array *list = &ir->block_instructions[b];
                for (u32 k = 0; k < list->count; k++) {
                    u32 v = list->items[k];
                    if (v >= original) continue;
                    Ir_Op op = (Ir_Op)ir->ops[v];
                    bool a_value = op != IR_CALL && op != IR_JUMP && op != IR_PARAMETER && op != IR_HOST && op != IR_CONSTANT && op != IR_DATA && op != IR_PROCEDURE && op != IR_SLOT;
                    bool b_value = op != IR_BRANCH && op != IR_RESULT && op != IR_RETURN && op != IR_JUMP && op != IR_PARAMETER && op != IR_CONSTANT && op != IR_DATA && op != IR_PROCEDURE && op != IR_SLOT && op != IR_CONVERT;
                    if (a_value) ir->a[v] = hoisted(ir, ir->a[v], copies, chosen);
                    if (b_value) ir->b[v] = hoisted(ir, ir->b[v], copies, chosen);
                    if (op == IR_SELECT) ir->c[v] = hoisted(ir, ir->c[v], copies, chosen);
                    if (op == IR_PHI || op == IR_CALL || op == IR_RETURN || op == IR_CALL_INDIRECT) {
                        u32 at = ir->c[v];
                        for (u32 i = 0; at != IR_NO_VALUE && i < ir->extra.items[at]; i++) ir->extra.items[at + 1 + i] = hoisted(ir, ir->extra.items[at + 1 + i], copies, chosen);
                    }
                    list = &ir->block_instructions[b];
                }
            }
        }
        scratch_end(scratch);
    }
}

// A comparison whose only use is a select of its block moves to just before
// that select, so the backend makes the two one cmp and one cmov. A
// comparison has no effect, and its operands come before it, so the move
// keeps the meaning.
void compares_sink(Ir *ir) {
    Temp scratch = scratch_begin(&ir->arena, 1);
    u32 *uses = ARENA_PUSH_ARRAY(scratch.arena, u32, ir->count + 1);
    u32 operands[512];
    for (u32 b = 0; b < ir->block_count; b++) {
        U32_Array *list = &ir->block_instructions[b];
        for (u32 k = 0; k < list->count; k++) {
            u32 count = operands_of(ir, list->items[k], operands, 512);
            for (u32 i = 0; i < count; i++) {
                if (operands[i] < ir->count) uses[operands[i]]++;
            }
        }
    }
    for (u32 b = 0; b < ir->block_count; b++) {
        U32_Array *list = &ir->block_instructions[b];
        for (u32 k = 0; k < list->count; k++) {
            u32 select = list->items[k];
            if (ir->ops[select] != IR_SELECT) continue;
            u32 compare = ir->a[select];
            Ir_Op op = (Ir_Op)ir->ops[compare];
            bool sinkable = op >= IR_EQUAL && op <= IR_GREATER_EQUAL && uses[compare] == 1 && ir->blocks[compare] == b && !is_float((Ir_Type)ir->types[ir->a[compare]]);
            u32 at = list->count;
            for (u32 j = 0; j < k && sinkable; j++) {
                if (list->items[j] == compare) at = j;
            }
            if (sinkable && at + 1 < k) {
                for (u32 j = at; j + 1 < k; j++) list->items[j] = list->items[j + 1];
                list->items[k - 1] = compare;
            }
        }
    }
    scratch_end(scratch);
}

// The vectors of 16 bytes as values. First each SSE operation of memory to
// memory becomes its value form: the loads of its operands, the operation,
// the store of the result. Then a slot of 16 bytes that only vectors use
// (whole loads and stores, copies of 16 bytes, its zeroing, the loads and
// stores of its lanes) has each use as a load or a store of the whole: a
// lane read is an extract of a load, a lane write a load, an insert and a
// store. Scalar replacement then makes the slot values of IR_V128, one field
// at offset 0, which the backend keeps in xmm registers.

static u32 vector_emit(Ir *ir, U32_Array *out, Ir_Op op, Ir_Type type, u32 block, u32 a, u32 b, u32 c, u8 b2) {
    u32 result = value_append(ir, op, type, block);
    ir->a[result] = a;
    ir->b[result] = b;
    ir->c[result] = c;
    ir->b2[result] = b2;
    u32_array_push(ir->arena, out, result);
    return result;
}

// Whether every use of the slot is one that the second step rewrites.
static bool vector_slot(Ir *ir, u32 slot) {
    bool result = ir->a[slot] == 16;
    u32 operands[512];
    for (u32 block = 0; block < ir->block_count && result; block++) {
        U32_Array *list = &ir->block_instructions[block];
        for (u32 k = 0; k < list->count && result; k++) {
            u32 v = list->items[k];
            Ir_Op op = (Ir_Op)ir->ops[v];
            u64 offset;
            bool address = op == IR_ADD && operand(ir, ir->a[v]) == slot && is_constant(ir, operand(ir, ir->b[v]));
            if (address) continue;
            if ((op == IR_VECTOR_LOAD || op == IR_VECTOR_STORE) && operand(ir, ir->a[v]) == slot) {
                if (op == IR_VECTOR_STORE && slot_offset(ir, slot, ir->b[v], &offset)) result = false;
                continue;
            }
            if ((op == IR_COPY && ir->c[v] == 16) && (operand(ir, ir->a[v]) == slot || operand(ir, ir->b[v]) == slot)) continue;
            if (op == IR_ZERO && operand(ir, ir->a[v]) == slot && ir->c[v] == 16) continue;
            if ((op == IR_LOAD || op == IR_STORE) && slot_offset(ir, slot, ir->a[v], &offset)) {
                Ir_Type type = op == IR_LOAD ? (Ir_Type)ir->types[v] : (Ir_Type)ir->types[operand(ir, ir->b[v])];
                u64 size = ir_size(type);
                if (type == IR_V128 || offset % size != 0 || offset + size > 16) result = false;
                if (op == IR_STORE && slot_offset(ir, slot, ir->b[v], &offset)) result = false;
                continue;
            }
            u32 count = operands_of(ir, v, operands, 512);
            for (u32 i = 0; i < count && result; i++) {
                if (slot_offset(ir, slot, operands[i], &offset)) result = false;
            }
        }
    }
    return result;
}

void vectors_promote(Ir *ir) {
    Temp scratch = scratch_begin(&ir->arena, 1);
    // The first step: the SSE operations in value form.
    bool any = false;
    for (u32 block = 0; block < ir->block_count; block++) {
        U32_Array *list = &ir->block_instructions[block];
        U32_Array out = {0};
        bool changed = false;
        for (u32 k = 0; k < list->count; k++) {
            u32 v = list->items[k];
            if (ir->ops[v] == IR_VECTOR) {
                u32 left = vector_emit(ir, &out, IR_VECTOR_LOAD, IR_V128, block, operand(ir, ir->b[v]), IR_NO_VALUE, IR_NO_VALUE, 0);
                u32 right = vector_emit(ir, &out, IR_VECTOR_LOAD, IR_V128, block, operand(ir, ir->c[v]), IR_NO_VALUE, IR_NO_VALUE, 0);
                u32 value = vector_emit(ir, &out, IR_VECTOR_VALUE, IR_V128, block, left, right, ir->types[v], ir->b2[v]);
                vector_emit(ir, &out, IR_VECTOR_STORE, IR_VOID, block, operand(ir, ir->a[v]), value, IR_NO_VALUE, 0);
                ir->ops[v] = IR_NOP;
                ir->replacements[v] = IR_NO_VALUE;
                changed = true;
                any = true;
            } else {
                u32_array_push(scratch.arena, &out, v);
            }
            list = &ir->block_instructions[block];
        }
        if (changed) {
            list->count = 0;
            for (u32 k = 0; k < out.count; k++) u32_array_push(ir->arena, list, out.items[k]);
        }
    }
    // The second step: the uses of each slot of vectors as whole loads and stores.
    u32 slots = ir->count;
    for (u32 slot = 0; slot < slots && any; slot++) {
        if (ir->ops[slot] != IR_SLOT || !vector_slot(ir, slot)) continue;
        for (u32 block = 0; block < ir->block_count; block++) {
            U32_Array *list = &ir->block_instructions[block];
            U32_Array out = {0};
            bool changed = false;
            for (u32 k = 0; k < list->count; k++) {
                u32 v = list->items[k];
                Ir_Op op = (Ir_Op)ir->ops[v];
                u64 offset;
                bool done = true;
                if (op == IR_COPY && ir->c[v] == 16 && (operand(ir, ir->a[v]) == slot || operand(ir, ir->b[v]) == slot)) {
                    u32 value = vector_emit(ir, &out, IR_VECTOR_LOAD, IR_V128, block, operand(ir, ir->b[v]), IR_NO_VALUE, IR_NO_VALUE, 0);
                    vector_emit(ir, &out, IR_VECTOR_STORE, IR_VOID, block, operand(ir, ir->a[v]), value, IR_NO_VALUE, 0);
                } else if (op == IR_ZERO && operand(ir, ir->a[v]) == slot) {
                    u32 zero = value_append(ir, IR_CONSTANT, IR_V128, block);
                    vector_emit(ir, &out, IR_VECTOR_STORE, IR_VOID, block, slot, zero, IR_NO_VALUE, 0);
                } else if (op == IR_LOAD && slot_offset(ir, slot, ir->a[v], &offset)) {
                    u32 whole = vector_emit(ir, &out, IR_VECTOR_LOAD, IR_V128, block, slot, IR_NO_VALUE, IR_NO_VALUE, 0);
                    // The load becomes the extract, so its uses read the lane.
                    ir->ops[v] = IR_VECTOR_EXTRACT;
                    ir->a[v] = whole;
                    ir->b[v] = IR_NO_VALUE;
                    ir->c[v] = (u32)(offset / ir_size((Ir_Type)ir->types[v]));
                    u32_array_push(scratch.arena, &out, v);
                } else if (op == IR_STORE && slot_offset(ir, slot, ir->a[v], &offset)) {
                    u32 value = operand(ir, ir->b[v]);
                    u32 whole = vector_emit(ir, &out, IR_VECTOR_LOAD, IR_V128, block, slot, IR_NO_VALUE, IR_NO_VALUE, 0);
                    u32 lane = (u32)(offset / ir_size((Ir_Type)ir->types[value]));
                    u32 inserted = vector_emit(ir, &out, IR_VECTOR_INSERT, IR_V128, block, whole, value, lane, 0);
                    vector_emit(ir, &out, IR_VECTOR_STORE, IR_VOID, block, slot, inserted, IR_NO_VALUE, 0);
                } else {
                    done = false;
                    u32_array_push(scratch.arena, &out, v);
                }
                if (done && op != IR_LOAD) {
                    ir->ops[v] = IR_NOP;
                    ir->replacements[v] = IR_NO_VALUE;
                }
                if (done) changed = true;
                list = &ir->block_instructions[block];
            }
            if (changed) {
                list->count = 0;
                for (u32 k = 0; k < out.count; k++) u32_array_push(ir->arena, list, out.items[k]);
            }
        }
    }
    scratch_end(scratch);
}

// The dominators of the blocks (Cooper, Harvey and Kennedy): the blocks in
// reverse postorder from the entry, then the immediate dominator of each one
// to a fixed point. Blocks that no edge reaches have none.
#define DOMINATORS_BLOCKS_MOST 8192

typedef struct Dominators {
    u32 *order;      // the blocks in reverse postorder
    u32 count;
    u32 *position;   // of each block in the order, or IR_NO_VALUE
    u32 *idom;       // the immediate dominator, or IR_NO_VALUE
} Dominators;

static u32 successors_of(Ir *ir, u32 block, u32 *out) {
    u32 last = terminator(ir, block);
    u32 count = 0;
    if (last != IR_NO_VALUE && ir->ops[last] == IR_JUMP) out[count++] = ir->a[last];
    if (last != IR_NO_VALUE && ir->ops[last] == IR_BRANCH) {
        out[count++] = ir->b[last];
        if (ir->c[last] != ir->b[last]) out[count++] = ir->c[last];
    }
    return count;
}

static void dominators_compute(Ir *ir, Arena *arena, Dominators *d) {
    u32 blocks = ir->block_count;
    d->order = ARENA_PUSH_ARRAY(arena, u32, blocks + 1);
    d->position = ARENA_PUSH_ARRAY(arena, u32, blocks + 1);
    d->idom = ARENA_PUSH_ARRAY(arena, u32, blocks + 1);
    for (u32 b = 0; b < blocks; b++) {
        d->position[b] = IR_NO_VALUE;
        d->idom[b] = IR_NO_VALUE;
    }
    // Postorder by an explicit stack: a block, and the next of its successors.
    u32 *stack = ARENA_PUSH_ARRAY(arena, u32, 2 * blocks + 2);
    u8 *seen = ARENA_PUSH_ARRAY(arena, u8, blocks + 1);
    u32 *post = ARENA_PUSH_ARRAY(arena, u32, blocks + 1);
    u32 post_count = 0;
    u32 depth = 0;
    stack[depth++] = 0;
    stack[depth++] = 0;
    seen[0] = 1;
    while (depth > 0) {
        u32 block = stack[depth - 2];
        u32 next = stack[depth - 1];
        u32 targets[2];
        u32 count = successors_of(ir, block, targets);
        if (next < count) {
            stack[depth - 1] = next + 1;
            u32 target = targets[next];
            if (!seen[target]) {
                seen[target] = 1;
                stack[depth++] = target;
                stack[depth++] = 0;
            }
        } else {
            post[post_count++] = block;
            depth -= 2;
        }
    }
    d->count = post_count;
    for (u32 i = 0; i < post_count; i++) {
        d->order[i] = post[post_count - 1 - i];
        d->position[d->order[i]] = i;
    }
    d->idom[0] = 0;
    bool changed = true;
    while (changed) {
        changed = false;
        for (u32 i = 1; i < d->count; i++) {
            u32 block = d->order[i];
            U32_Array *predecessors = &ir->block_predecessors[block];
            u32 best = IR_NO_VALUE;
            for (u32 p = 0; p < predecessors->count; p++) {
                u32 x = predecessors->items[p];
                if (d->idom[x] == IR_NO_VALUE) continue;
                if (best == IR_NO_VALUE) {
                    best = x;
                } else {
                    // The common dominator of the two, by their positions.
                    u32 y = best;
                    while (x != y) {
                        while (d->position[x] > d->position[y]) x = d->idom[x];
                        while (d->position[y] > d->position[x]) y = d->idom[y];
                    }
                    best = x;
                }
            }
            if (best != IR_NO_VALUE && d->idom[block] != best) {
                d->idom[block] = best;
                changed = true;
            }
        }
    }
}

static bool dominates(Dominators *d, u32 a, u32 b) {
    bool result = false;
    u32 at = b;
    bool walking = d->idom[at] != IR_NO_VALUE;
    while (walking) {
        if (at == a) result = true;
        walking = !result && at != 0;
        at = d->idom[at];
    }
    return result;
}

// Value numbering over the dominator tree: a pure instruction equal to one
// whose block dominates its own (or that comes before it in its block) gives
// way to it. Equal: the same operation, type, flags and operands, after the
// replacements before it.
#define NUMBERING_SLOTS_MOST (1u << 16)

static bool numbered_op(Ir_Op op) {
    return speculable(op) && op != IR_CONSTANT && op != IR_DATA && op != IR_PROCEDURE;
}

static u32 numbering_hash(Ir *ir, u32 v) {
    u32 hash = ir->ops[v] * 0x9E3779B1u;
    hash = (hash ^ ir->types[v]) * 0x85EBCA6Bu;
    hash = (hash ^ ir->b2[v]) * 0xC2B2AE35u;
    hash = (hash ^ operand(ir, ir->a[v])) * 0x9E3779B1u;
    hash = (hash ^ operand(ir, ir->b[v])) * 0x85EBCA6Bu;
    u32 c = ir->ops[v] == IR_SELECT || ir->ops[v] == IR_VECTOR_VALUE ? operand(ir, ir->c[v]) : ir->c[v];
    hash = (hash ^ c) * 0xC2B2AE35u;
    return hash ^ (hash >> 16);
}

static bool numbering_equal(Ir *ir, u32 v, u32 w) {
    bool select = ir->ops[v] == IR_SELECT;
    u32 vc = select ? operand(ir, ir->c[v]) : ir->c[v];
    u32 wc = select ? operand(ir, ir->c[w]) : ir->c[w];
    return ir->ops[v] == ir->ops[w] && ir->types[v] == ir->types[w] && ir->b2[v] == ir->b2[w] &&
           operand(ir, ir->a[v]) == operand(ir, ir->a[w]) && operand(ir, ir->b[v]) == operand(ir, ir->b[w]) && vc == wc;
}

void values_number(Ir *ir) {
    if (ir->block_count > 0 && ir->block_count <= DOMINATORS_BLOCKS_MOST) {
        Temp scratch = scratch_begin(&ir->arena, 1);
        Dominators d;
        dominators_compute(ir, scratch.arena, &d);
        // Open addressing of the values that a later one may take; a slot
        // holds the value + 1. Past half full, the numbering stops.
        u32 capacity = 1024;
        while (capacity < 2 * ir->count && capacity < NUMBERING_SLOTS_MOST) capacity *= 2;
        u32 *slots = ARENA_PUSH_ARRAY(scratch.arena, u32, capacity);
        u32 used = 0;
        for (u32 i = 0; i < d.count; i++) {
            u32 block = d.order[i];
            U32_Array *list = &ir->block_instructions[block];
            for (u32 k = 0; k < list->count; k++) {
                u32 v = list->items[k];
                if (!numbered_op((Ir_Op)ir->ops[v])) continue;
                u32 slot = numbering_hash(ir, v) & (capacity - 1);
                u32 found = IR_NO_VALUE;
                while (slots[slot] != 0 && found == IR_NO_VALUE) {
                    u32 w = slots[slot] - 1;
                    if (ir->ops[w] != IR_NOP && numbering_equal(ir, v, w) && dominates(&d, ir->blocks[w], block)) found = w;
                    slot = (slot + 1) & (capacity - 1);
                }
                if (found != IR_NO_VALUE) {
                    replace(ir, v, found);
                } else if (used * 2 < capacity) {
                    while (slots[slot] != 0) slot = (slot + 1) & (capacity - 1);
                    slots[slot] = v + 1;
                    used++;
                }
            }
        }
        nops_remove(ir);
        ir_resolve_operands(ir);
        scratch_end(scratch);
    }
}

// Loop-invariant motion: for a loop header whose one block from outside the
// loop ends with a jump to it (its preheader), each pure instruction of the
// loop whose operands all come from outside the loop moves to the end of the
// preheader. Only instructions that cannot trap move: the loop may run zero
// times. The loop of a header: the blocks that reach a back edge to it
// without passing it.
#define INVARIANTS_MOST 16

void invariants_hoist(Ir *ir) {
    if (ir->block_count > 1 && ir->block_count <= DOMINATORS_BLOCKS_MOST) {
        Temp scratch = scratch_begin(&ir->arena, 1);
        Dominators d;
        dominators_compute(ir, scratch.arena, &d);
        u32 blocks = ir->block_count;
        u8 *in_loop = ARENA_PUSH_ARRAY(scratch.arena, u8, blocks + 1);
        u32 *stack = ARENA_PUSH_ARRAY(scratch.arena, u32, blocks + 1);
        // Inner loops first: the headers in reverse order of their positions.
        for (u32 i = d.count; i > 0; i--) {
            u32 header = d.order[i - 1];
            U32_Array *predecessors = &ir->block_predecessors[header];
            u32 outside = IR_NO_VALUE;
            u32 outside_count = 0;
            bool loop = false;
            for (u32 b = 0; b < blocks; b++) in_loop[b] = 0;
            in_loop[header] = 1;
            u32 depth = 0;
            for (u32 p = 0; p < predecessors->count; p++) {
                u32 from = predecessors->items[p];
                if (dominates(&d, header, from)) {
                    loop = true;
                    if (!in_loop[from]) {
                        in_loop[from] = 1;
                        stack[depth++] = from;
                    }
                } else {
                    outside = from;
                    outside_count++;
                }
            }
            if (!loop || outside_count != 1) continue;
            u32 last = terminator(ir, outside);
            if (last == IR_NO_VALUE || ir->ops[last] != IR_JUMP) continue;
            while (depth > 0) {
                u32 block = stack[--depth];
                U32_Array *from = &ir->block_predecessors[block];
                for (u32 p = 0; p < from->count; p++) {
                    if (!in_loop[from->items[p]]) {
                        in_loop[from->items[p]] = 1;
                        stack[depth++] = from->items[p];
                    }
                }
            }
            // The instructions of the loop in the order of the blocks, so an
            // invariant that reads an invariant before it moves after it.
            u32 moved = 0;
            u32 operands[512];
            for (u32 j = 0; j < d.count && moved < INVARIANTS_MOST; j++) {
                u32 block = d.order[j];
                if (!in_loop[block]) continue;
                U32_Array *list = &ir->block_instructions[block];
                u32 kept = 0;
                for (u32 k = 0; k < list->count; k++) {
                    u32 v = list->items[k];
                    bool invariant = numbered_op((Ir_Op)ir->ops[v]) && moved < INVARIANTS_MOST;
                    if (invariant) {
                        u32 count = operands_of(ir, v, operands, 512);
                        for (u32 o = 0; o < count && invariant; o++) {
                            u32 x = operands[o];
                            bool constant_like = ir->ops[x] == IR_CONSTANT || ir->ops[x] == IR_DATA || ir->ops[x] == IR_PROCEDURE || ir->ops[x] == IR_SLOT;
                            if (!constant_like && in_loop[ir->blocks[x]]) invariant = false;
                        }
                    }
                    if (invariant) {
                        U32_Array *target = &ir->block_instructions[outside];
                        u32_array_push(ir->arena, target, v);
                        target = &ir->block_instructions[outside];
                        u32 jump = target->items[target->count - 2];
                        target->items[target->count - 2] = v;
                        target->items[target->count - 1] = jump;
                        ir->blocks[v] = outside;
                        moved++;
                        list = &ir->block_instructions[block];
                    } else {
                        list->items[kept++] = v;
                    }
                }
                list->count = kept;
            }
        }
        scratch_end(scratch);
    }
}
