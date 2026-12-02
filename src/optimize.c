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
static u32 value_append(Ir *ir, Ir_Op op, Ir_Type type, u32 block);

static u32 constant_append(Ir *ir, Ir_Type type, i64 value) {
    u32 result = value_append(ir, IR_CONSTANT, type, IR_NO_VALUE);
    ir->constants[result] = value;
    return result;
}

// An instruction of the block before the one at a place of its list.
static void insert_before(Ir *ir, u32 block, u32 place, u32 value) {
    U32_Array *list = &ir->block_instructions[block];
    u32_array_push(ir->arena, list, value);
    list = &ir->block_instructions[block];
    for (u32 i = list->count - 1; i > place; i--) list->items[i] = list->items[i - 1];
    list->items[place] = value;
}

// A division or a remainder by a power of 2 of at least 2: an unsigned one
// is a shift or an and; a signed division of 64 bits adds 2^k - 1 to a
// negative dividend first, then shifts, which rounds toward zero as idiv.
// A narrower signed one keeps its division: its logical shift would see the
// sign bits above its width. Gives whether v changed.
static bool power_divide(Ir *ir, u32 v, u32 block, u32 place) {
    bool result = false;
    Ir_Op op = (Ir_Op)ir->ops[v];
    Ir_Type type = (Ir_Type)ir->types[v];
    bool is_signed = ir->b2[v] != 0;
    u32 a = operand(ir, ir->a[v]);
    u64 divisor = (u64)ir->constants[operand(ir, ir->b[v])];
    u32 power = 0;
    while (power < 63 && ((u64)1 << power) < divisor) power++;
    bool exact = divisor >= 2 && ((u64)1 << power) == divisor && ir->types[a] == type;
    u32 width = (u32)(8 * (type == IR_S8 || type == IR_U8 ? 1 : type == IR_S16 || type == IR_U16 ? 2 : type == IR_S32 || type == IR_U32 ? 4 : 8));
    if (exact && !is_signed && power < width) {
        // Each constant goes to its own statement first: an append can move
        // the arrays, and C does not order the address of the left side
        // against the call.
        u32 constant = constant_append(ir, type, op == IR_DIVIDE ? (i64)power : (i64)(divisor - 1));
        ir->ops[v] = op == IR_DIVIDE ? IR_SHIFT_RIGHT : IR_AND;
        ir->b[v] = constant;
        ir->c[v] = op == IR_DIVIDE ? width : IR_NO_VALUE;
        ir->b2[v] = 0;
        result = true;
    } else if (exact && is_signed && op == IR_DIVIDE && type == IR_64 && power < 63) {
        u32 sign = value_append(ir, IR_SHIFT_RIGHT, type, block);
        u32 sixty_three = constant_append(ir, type, 63);
        ir->a[sign] = a;
        ir->b[sign] = sixty_three;
        ir->c[sign] = 64;
        ir->b2[sign] = 1;
        u32 bias = value_append(ir, IR_SHIFT_RIGHT, type, block);
        u32 shift = constant_append(ir, type, (i64)(64 - power));
        ir->a[bias] = sign;
        ir->b[bias] = shift;
        ir->c[bias] = 64;
        u32 sum = value_append(ir, IR_ADD, type, block);
        ir->a[sum] = a;
        ir->b[sum] = bias;
        insert_before(ir, block, place, sum);
        insert_before(ir, block, place, bias);
        insert_before(ir, block, place, sign);
        u32 power_constant = constant_append(ir, type, (i64)power);
        ir->ops[v] = IR_SHIFT_RIGHT;
        ir->a[v] = sum;
        ir->b[v] = power_constant;
        ir->c[v] = 64;
        ir->b2[v] = 1;
        result = true;
    }
    return result;
}

// A convert back to the type of x of a convert of x to a narrower unsigned
// type, when x fits that type: the high bits of a logical right shift of 64
// bits, or an and with a mask that fits. The pair keeps x, so the value is x;
// gives x, else IR_NO_VALUE. The words of a random generator take this form.
static u32 convert_round_trip(Ir *ir, u32 v, u32 inner) {
    u32 result = IR_NO_VALUE;
    if (inner < ir->count && ir->ops[inner] == IR_CONVERT) {
        Ir_Type narrow = (Ir_Type)ir->types[inner];
        u32 x = operand(ir, ir->a[inner]);
        u32 bits = narrow == IR_U8 ? 8 : narrow == IR_U16 ? 16 : narrow == IR_U32 ? 32 : 0;
        bool fits = false;
        if (bits != 0 && x < ir->count && ir->types[x] == ir->types[v] && ir->types[x] == IR_64) {
            u32 y = operand(ir, ir->b[x]);
            if (ir->ops[x] == IR_SHIFT_RIGHT && ir->b2[x] == 0 && is_constant(ir, y)) {
                fits = (u64)ir->constants[y] >= 64 - bits && (u64)ir->constants[y] < 64;
            } else if (ir->ops[x] == IR_AND && is_constant(ir, y)) {
                fits = ir->constants[y] >= 0 && (u64)ir->constants[y] <= ((u64)1 << bits) - 1;
            }
        }
        if (fits) result = x;
    }
    return result;
}

// The mask of (x >> k) << k: a shift left of 64 bits by a constant k of a
// logical shift right of x by the same k, or 0 when v is not that form.
static i64 shift_pair_mask(Ir *ir, u32 v, u32 a, u32 b) {
    i64 result = 0;
    bool left = ir->types[v] == IR_64 && is_constant(ir, b) && a < ir->count && ir->ops[a] == IR_SHIFT_RIGHT && ir->types[a] == IR_64 && ir->b2[a] == 0;
    u32 right = left ? operand(ir, ir->b[a]) : IR_NO_VALUE;
    if (left && is_constant(ir, right) && ir->constants[right] == ir->constants[b] && ir->constants[b] > 0 && ir->constants[b] < 64) {
        result = (i64)(~(u64)0 << ir->constants[b]);
    }
    return result;
}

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
                    } else if (op == IR_SHIFT_LEFT && shift_pair_mask(ir, v, a, b) != 0) {
                        // (x >> k) << k, logical, of 64 bits: x with its k low
                        // bits cleared, one and with a mask.
                        i64 mask = shift_pair_mask(ir, v, a, b);
                        u32 constant = constant_append(ir, IR_64, mask);
                        ir->ops[v] = IR_AND;
                        ir->a[v] = operand(ir, ir->a[a]);
                        ir->b[v] = constant;
                        ir->c[v] = IR_NO_VALUE;
                        ir->b2[v] = 0;
                        changed = true;
                    }
                }
            } else if ((op == IR_DIVIDE || op == IR_REMAINDER) && !floats && is_constant(ir, b) && !is_constant(ir, a) && power_divide(ir, v, block, k)) {
                // The inserted instructions come before v: the walk goes on after it.
                list = &ir->block_instructions[block];
                while (list->items[k] != v) k++;
                changed = true;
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
            } else if (op == IR_CONVERT && !floats && convert_round_trip(ir, v, a) != IR_NO_VALUE) {
                replace(ir, v, convert_round_trip(ir, v, a));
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

static u32 operands_of(Ir *ir, u32 v, u32 *out, u32 most);

// The block of each use of a value, or false when its uses are in more
// than one block or outside the allowed one: one scan of the procedure.
static bool uses_in_one_block(Ir *ir, u32 value, u32 *block_out, u32 except) {
    bool result = true;
    *block_out = IR_NO_VALUE;
    u32 operands[512];
    for (u32 b = 0; b < ir->block_count && result; b++) {
        U32_Array *list = &ir->block_instructions[b];
        for (u32 k = 0; k < list->count && result; k++) {
            u32 w = list->items[k];
            if (w == except) continue;
            u32 count = operands_of(ir, w, operands, 512);
            for (u32 i = 0; i < count && result; i++) {
                if (operands[i] != value) continue;
                if (*block_out == IR_NO_VALUE) *block_out = b;
                else if (*block_out != b) result = false;
            }
        }
    }
    return result;
}

// Jump threading: a block of phis and a branch on one of them, whose
// operands are all constants, sends each predecessor straight to the side
// that its constant chooses. Each other phi of the block, read in one side
// only, becomes a phi of that side. An inlined procedure that returns a
// value and a flag ("value, ok := find(...); if ok {...}") then takes one
// path for each of its returns, with no merge, no flag and no select.
static bool branches_thread(Ir *ir) {
    bool changed = false;
    for (u32 block = 1; block < ir->block_count; block++) {
        U32_Array *list = &ir->block_instructions[block];
        u32 last = terminator(ir, block);
        if (last == IR_NO_VALUE || ir->ops[last] != IR_BRANCH || ir->b[last] == ir->c[last]) continue;
        u32 phi_count = 0;
        while (phi_count < list->count && ir->ops[list->items[phi_count]] == IR_PHI) phi_count++;
        if (phi_count + 1 != list->count || phi_count > 64) continue;
        u32 condition = operand(ir, ir->a[last]);
        if (condition >= ir->count || ir->ops[condition] != IR_PHI || ir->blocks[condition] != block) continue;
        u32 sides[2] = {ir->b[last], ir->c[last]};
        bool fits = sides[0] != block && sides[1] != block;
        for (u32 s = 0; s < 2 && fits; s++) {
            U32_Array *side = &ir->block_instructions[sides[s]];
            fits = ir->block_predecessors[sides[s]].count == 1 && side->count > 0 && ir->ops[side->items[0]] != IR_PHI;
        }
        U32_Array *predecessors = &ir->block_predecessors[block];
        u32 operands = ir->c[condition];
        for (u32 i = 0; i < predecessors->count && fits; i++) {
            u32 from = predecessors->items[i];
            u32 jump = terminator(ir, from);
            fits = from != block && from != sides[0] && from != sides[1] && is_constant(ir, operand(ir, ir->extra.items[operands + 1 + i])) &&
                   jump != IR_NO_VALUE && (ir->ops[jump] == IR_JUMP || (ir->ops[jump] == IR_BRANCH && ir->b[jump] != ir->c[jump] &&
                   ir->b[jump] != sides[0] && ir->b[jump] != sides[1] && ir->c[jump] != sides[0] && ir->c[jump] != sides[1]));
        }
        u32 where = IR_NO_VALUE;
        if (fits) fits = uses_in_one_block(ir, condition, &where, last) && where == IR_NO_VALUE;
        // Each other phi is read in one side only.
        u32 targets[64];
        for (u32 k = 0; k < phi_count && fits; k++) {
            u32 phi = list->items[k];
            targets[k] = IR_NO_VALUE;
            if (phi == condition) continue;
            fits = uses_in_one_block(ir, phi, &where, IR_NO_VALUE) && (where == IR_NO_VALUE || where == sides[0] || where == sides[1]);
            targets[k] = where;
        }
        if (!fits) continue;
        // The new predecessors of each side, in the order of those of the block.
        u32 count = predecessors->count;
        u32 chosen[64];
        if (count > 64) continue;
        u32 side_counts[2] = {0, 0};
        for (u32 i = 0; i < count; i++) {
            u32 value = operand(ir, ir->extra.items[operands + 1 + i]);
            bool taken = ir->constants[value] != 0;
            chosen[i] = taken ? sides[0] : sides[1];
            side_counts[taken ? 0 : 1]++;
        }
        // If every predecessor chooses the same side, fold the branch to a jump
        // instead of creating a 0-operand phi in the dead side.
        if (side_counts[0] == 0 || side_counts[1] == 0) {
            u32 keep = side_counts[0] > 0 ? sides[0] : sides[1];
            u32 drop = side_counts[0] > 0 ? sides[1] : sides[0];
            ir->ops[last] = IR_JUMP;
            ir->a[last] = keep;
            ir->b[last] = IR_NO_VALUE;
            ir->c[last] = IR_NO_VALUE;
            edge_remove(ir, block, drop);
            changed = true;
            continue;
        }
        for (u32 s = 0; s < 2; s++) ir->block_predecessors[sides[s]].count = 0;
        for (u32 i = 0; i < count; i++) {
            u32 from = ir->block_predecessors[block].items[i];
            u32 jump = terminator(ir, from);
            if (ir->ops[jump] == IR_JUMP) {
                ir->a[jump] = chosen[i];
            } else if (ir->b[jump] == block) {
                ir->b[jump] = chosen[i];
            } else {
                ir->c[jump] = chosen[i];
            }
            u32_array_push(ir->arena, &ir->block_predecessors[chosen[i]], from);
        }
        // Each other phi becomes a phi of its side, over the predecessors that chose it.
        for (u32 k = 0; k < phi_count; k++) {
            u32 phi = ir->block_instructions[block].items[k];
            if (phi == condition || targets[k] == IR_NO_VALUE) continue;
            u32 side = targets[k];
            u32 side_count = ir->block_predecessors[side].count;
            u32 moved = value_append(ir, IR_PHI, (Ir_Type)ir->types[phi], side);
            u32 phi_list = list_add(ir, side_count);
            ir->c[moved] = phi_list;
            u32 at = 0;
            for (u32 i = 0; i < count; i++) {
                if (chosen[i] != side) continue;
                ir->extra.items[phi_list + 1 + at] = operand(ir, ir->extra.items[ir->c[phi] + 1 + i]);
                at++;
            }
            insert_before(ir, side, 0, moved);
            replace(ir, phi, moved);
        }
        // The condition, the phis that nothing reads and the branch go with the block.
        list = &ir->block_instructions[block];
        for (u32 k = 0; k < list->count; k++) {
            u32 v = list->items[k];
            if (ir->ops[v] == IR_PHI || v == last) {
                ir->ops[v] = IR_NOP;
                ir->replacements[v] = IR_NO_VALUE;
            }
        }
        ir->block_instructions[block].count = 0;
        ir->block_predecessors[block].count = 0;
        changed = true;
    }
    return changed;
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
        u32 join_phis = 0;
        for (u32 k = 0; k < phis->count && integers && ir->ops[phis->items[k]] == IR_PHI; k++) {
            if (is_float((Ir_Type)ir->types[phis->items[k]])) integers = false;
            join_phis++;
        }
        // Each phi costs a select and keeps both of its values live: past
        // two, the branch costs less unless it mispredicts. The state of a
        // tokenizer (in a word or not) changes three values on a branch that
        // the processor predicts well.
        if (!integers || join_phis > 2) continue;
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
    // The size and the alignment of a slot, the section and the offset of
    // data, and a procedure are numbers, not values; a replaced nop has none.
    bool numbers = op == IR_NOP || op == IR_SLOT || op == IR_DATA || op == IR_PROCEDURE || op == IR_CONSTANT;
    bool a_value = op != IR_CALL && op != IR_JUMP && op != IR_PARAMETER && op != IR_HOST && !numbers;
    bool b_value = op != IR_BRANCH && op != IR_RESULT && op != IR_RETURN && op != IR_JUMP && op != IR_PARAMETER && op != IR_LOAD && !numbers;
    if (a_value && ir->a[v] != IR_NO_VALUE && ir->a[v] < ir->count && count < most) out[count++] = operand(ir, ir->a[v]);
    if (b_value && ir->b[v] != IR_NO_VALUE && ir->b[v] < ir->count && count < most) out[count++] = operand(ir, ir->b[v]);
    bool c_value = op == IR_SELECT || op == IR_ATOMIC || op == IR_VECTOR || op == IR_MOVE || op == IR_X86 || op == IR_LOAD || op == IR_STORE ||
                   op == IR_VECTOR_LOAD || op == IR_VECTOR_STORE;
    if (c_value && ir->c[v] != IR_NO_VALUE && count < most) out[count++] = operand(ir, ir->c[v]);
    if (op == IR_PHI || op == IR_CALL || op == IR_RETURN || op == IR_CALL_INDIRECT || op == IR_SYSCALL || op == IR_HOST) {
        u32 list = ir->c[v];
        for (u32 i = 0; list != IR_NO_VALUE && i < ir->extra.items[list] && count < most; i++) out[count++] = operand(ir, ir->extra.items[list + 1 + i]);
    }
    return count;
}

// An instruction that a program sees even with no use of its value: a
// write, a call, a trap, a volatile load, a division that can trap. A plain
// load that nothing reads goes, as in LLVM: the language gives no meaning to
// the fault of a load whose value is not used.
static bool has_effect(Ir_Op op) {
    return op == IR_STORE || op == IR_CALL || op == IR_CALL_INDIRECT || op == IR_RETURN || op == IR_JUMP || op == IR_BRANCH ||
           op == IR_TRAP || op == IR_COPY || op == IR_ZERO || op == IR_BOUNDS || op == IR_ATOMIC || op == IR_FENCE ||
           op == IR_SYSCALL || op == IR_HOST || op == IR_SET_CONTEXT || op == IR_BREAKPOINT || op == IR_CYCLES || op == IR_CPUID || op == IR_XGETBV || op == IR_RDRAND || op == IR_RDSEED ||
           op == IR_DIVIDE || op == IR_REMAINDER || op == IR_PARAMETER || op == IR_VECTOR ||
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
            bool effect = has_effect((Ir_Op)ir->ops[v]) || (ir->ops[v] == IR_LOAD && (ir->b2[v] & LOAD_VOLATILE));
            if (effect && !live[v]) {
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
            bool plain_access = (op == IR_LOAD && !(ir->b2[v] & LOAD_VOLATILE)) ||
                                (op == IR_STORE && !(ir->b2[v] & STORE_VOLATILE)) ||
                                op == IR_VECTOR_LOAD || op == IR_VECTOR_STORE;
            if (plain_access && slot_offset(ir, slot, ir->a[v], &offset)) {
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
            if (ir->ops[copy] != IR_COPY || (ir->b2[copy] & COPY_VOLATILE)) continue;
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
                    bool write = (op == IR_STORE && !(ir->b2[v] & STORE_VOLATILE) && slot_offset(ir, source, ir->a[v], &offset)) || (op == IR_ZERO && operand(ir, ir->a[v]) == source);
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

#define COPY_SPLIT_MOST 64

// The loads and stores of each slot at a constant offset, as lists by slot:
// the shapes of its fields.
typedef struct Slot_Shapes {
    u32 *first;       // by slot: the first access + 1, or 0
    u32 *next;        // by access: the next access of its slot + 1, or 0
    u64 *offsets;
    u8 *types;
    u32 count;
} Slot_Shapes;

static u32 slot_base(Ir *ir, u32 address, u64 *offset);

static void slot_shapes_find(Ir *ir, Arena *arena, Slot_Shapes *s) {
    s->first = ARENA_PUSH_ARRAY(arena, u32, ir->count + 1);
    s->next = ARENA_PUSH_ARRAY(arena, u32, ir->count + 1);
    s->offsets = ARENA_PUSH_ARRAY(arena, u64, ir->count + 1);
    s->types = ARENA_PUSH_ARRAY(arena, u8, ir->count + 1);
    s->count = 0;
    for (u32 block = 0; block < ir->block_count; block++) {
        U32_Array *list = &ir->block_instructions[block];
        for (u32 k = 0; k < list->count; k++) {
            u32 v = list->items[k];
            Ir_Op op = (Ir_Op)ir->ops[v];
            u64 offset;
            u32 slot = op == IR_LOAD || op == IR_STORE ? slot_base(ir, ir->a[v], &offset) : IR_NO_VALUE;
            if (slot == IR_NO_VALUE) continue;
            Ir_Type type = op == IR_LOAD ? (Ir_Type)ir->types[v] : (Ir_Type)ir->types[operand(ir, ir->b[v])];
            u32 i = s->count++;
            s->offsets[i] = offset;
            s->types[i] = (u8)type;
            s->next[i] = s->first[slot];
            s->first[slot] = i + 1;
        }
    }
}

// The type of an access of the slot that starts at the offset and fits in
// size bytes, or IR_VOID: the piece of a split copy takes the shape of a field.
static Ir_Type copy_piece_type(Slot_Shapes *s, u32 slot, u64 offset, u64 size) {
    Ir_Type result = IR_VOID;
    for (u32 i = s->first[slot]; i != 0 && result == IR_VOID; i = s->next[i - 1]) {
        Ir_Type type = (Ir_Type)s->types[i - 1];
        if (s->offsets[i - 1] == offset && type != IR_V128 && ir_size(type) <= size && offset % ir_size(type) == 0) result = type;
    }
    return result;
}

// The slot of an address that is a slot or a slot plus a constant, or IR_NO_VALUE.
static u32 slot_base(Ir *ir, u32 address, u64 *offset) {
    u32 result = IR_NO_VALUE;
    u32 x = operand(ir, address);
    if (x != IR_NO_VALUE && ir->ops[x] == IR_SLOT) {
        result = x;
        *offset = 0;
    } else if (x != IR_NO_VALUE && ir->ops[x] == IR_ADD) {
        u32 base = operand(ir, ir->a[x]);
        if (base != IR_NO_VALUE && ir->ops[base] == IR_SLOT && slot_offset(ir, base, x, offset)) result = base;
    }
    return result;
}

// A copy of at most 64 bytes to or from a slot becomes its loads, then its
// stores, piece by piece in the shapes of the fields of the slots, so that
// scalar replacement sees fields: a record built by a compound literal and
// copied into a variable, or a slice returned into a slot. The loads come
// before the stores, so the bytes may overlap as in a copy.
static void copies_split(Ir *ir, Arena *scratch) {
    Temp shapes_temp = temp_begin(scratch);
    Slot_Shapes shapes;
    u32 shaped = ir->count;
    slot_shapes_find(ir, scratch, &shapes);
    for (u32 block = 0; block < ir->block_count; block++) {
        U32_Array *list = &ir->block_instructions[block];
        for (u32 k = 0; k < list->count; k++) {
            u32 copy = list->items[k];
            if (ir->ops[copy] != IR_COPY || (ir->b2[copy] & COPY_VOLATILE) || ir->c[copy] == 0 || ir->c[copy] > COPY_SPLIT_MOST) continue;
            u64 target_offset = 0;
            u64 source_offset = 0;
            u32 target_slot = slot_base(ir, ir->a[copy], &target_offset);
            u32 source_slot = slot_base(ir, ir->b[copy], &source_offset);
            if (target_slot == IR_NO_VALUE && source_slot == IR_NO_VALUE) continue;
            u64 size = ir->c[copy];
            Ir_Type types[COPY_SPLIT_MOST];
            u64 offsets[COPY_SPLIT_MOST];
            u32 pieces = 0;
            u64 at = 0;
            while (at < size) {
                Ir_Type type = IR_VOID;
                if (source_slot < shaped) type = copy_piece_type(&shapes, source_slot, source_offset + at, size - at);
                if (type == IR_VOID && target_slot < shaped) type = copy_piece_type(&shapes, target_slot, target_offset + at, size - at);
                if (type == IR_VOID) {
                    u64 left = size - at;
                    type = left >= 8 && at % 8 == 0 ? IR_64 : left >= 4 && at % 4 == 0 ? IR_U32 : left >= 2 && at % 2 == 0 ? IR_U16 : IR_U8;
                }
                types[pieces] = type;
                offsets[pieces] = at;
                pieces++;
                at += ir_size(type);
            }
            Temp temp = temp_begin(scratch);
            u32 *rebuilt = ARENA_PUSH_ARRAY(scratch, u32, list->count + 4 * pieces + 4);
            u32 count = 0;
            for (u32 j = 0; j < k; j++) rebuilt[count++] = list->items[j];
            u32 target = operand(ir, ir->a[copy]);
            u32 source = operand(ir, ir->b[copy]);
            u32 loaded[COPY_SPLIT_MOST];
            for (u32 i = 0; i < pieces; i++) {
                u32 from = source;
                if (offsets[i] != 0) {
                    u32 step = value_append(ir, IR_CONSTANT, IR_64, block);
                    ir->constants[step] = (i64)offsets[i];
                    from = value_append(ir, IR_ADD, IR_64, block);
                    ir->a[from] = source;
                    ir->b[from] = step;
                    rebuilt[count++] = from;
                }
                loaded[i] = value_append(ir, IR_LOAD, types[i], block);
                ir->a[loaded[i]] = from;
                rebuilt[count++] = loaded[i];
            }
            for (u32 i = 0; i < pieces; i++) {
                u32 to = target;
                if (offsets[i] != 0) {
                    u32 step = value_append(ir, IR_CONSTANT, IR_64, block);
                    ir->constants[step] = (i64)offsets[i];
                    to = value_append(ir, IR_ADD, IR_64, block);
                    ir->a[to] = target;
                    ir->b[to] = step;
                    rebuilt[count++] = to;
                }
                u32 store = value_append(ir, IR_STORE, IR_VOID, block);
                ir->a[store] = to;
                ir->b[store] = loaded[i];
                rebuilt[count++] = store;
            }
            u32 after = count;
            for (u32 j = k + 1; j < list->count; j++) rebuilt[count++] = list->items[j];
            ir->ops[copy] = IR_NOP;
            list = &ir->block_instructions[block];
            list->count = 0;
            for (u32 j = 0; j < count; j++) u32_array_push(ir->arena, list, rebuilt[j]);
            k = after - 1;
            temp_end(temp);
        }
    }
    temp_end(shapes_temp);
}

static void scalar_replace(Ir *ir, Arena *scratch) {
    copy_forward(ir, scratch);
    copies_split(ir, scratch);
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

// The rounds of the folding and of the control flow; convert says whether
// if-conversion runs, which the pass before inlining leaves to the pass
// after it: a branch on the result of a call becomes a branch on a phi of
// constants there, which threading takes, and a select would hide it.
static void optimize_rounds(Ir *ir, bool convert) {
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
        if (branches_thread(ir)) changed = true;
        nops_remove(ir);
        // If-conversion waits for a round where nothing else changes (or the
        // last two rounds): the threading of a branch on a phi of constants
        // must see the branch first.
        bool convert_now = convert && (!changed || round + 2 >= ROUNDS_MOST);
        if (convert_now && branches_convert(ir)) changed = true;
        if (blocks_merge(ir)) changed = true;
        nops_remove(ir);
    }
    if (unreachable_remove(ir, scratch.arena)) nops_remove(ir);
    dead_remove(ir, scratch.arena);
    ir_resolve_operands(ir);
    scratch_end(scratch);
}

void optimize(Ir *ir) {
    optimize_rounds(ir, true);
}

void optimize_before_inlining(Ir *ir) {
    optimize_rounds(ir, false);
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

// The operand through its copy, made once in the entry for each type and
// bits: the constants of one value share their copy.
static u32 hoisted(Ir *ir, u32 value, u32 *copies, const u8 *chosen, const u32 *groups) {
    u32 result = value;
    if (hoist_wanted(ir, value) && value < ir->count && groups[value] != IR_NO_VALUE && chosen[groups[value]]) {
        value = groups[value];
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
            // Each constant to the first constant of its type and bits (its
            // group), by a table of open addressing that only answers lookups:
            // the groups follow the order of the values.
            u32 *groups = ARENA_PUSH_ARRAY_UNINITIALIZED(scratch.arena, u32, original + 1);
            u32 table_size = 64;
            while (table_size < 2 * original + 2) table_size *= 2;
            u32 *table = ARENA_PUSH_ARRAY_UNINITIALIZED(scratch.arena, u32, table_size);
            for (u32 i = 0; i < table_size; i++) table[i] = IR_NO_VALUE;
            for (u32 x = 0; x < original; x++) {
                groups[x] = IR_NO_VALUE;
                if (!hoist_wanted(ir, x)) continue;
                u64 key = (u64)ir->constants[x] * 0x9E3779B97F4A7C15ull + ir->types[x];
                u32 at = (u32)(key >> 32) & (table_size - 1);
                while (table[at] != IR_NO_VALUE && !(ir->constants[table[at]] == ir->constants[x] && ir->types[table[at]] == ir->types[x])) {
                    at = (at + 1) & (table_size - 1);
                }
                if (table[at] == IR_NO_VALUE) table[at] = x;
                groups[x] = table[at];
            }
            // The constants that the loops read most: their reads, by group, then the most of each class.
            u32 *reads = ARENA_PUSH_ARRAY(scratch.arena, u32, original + 1);
            u32 operand_list[512];
            for (u32 b = 0; b < blocks; b++) {
                if (!cyclic[b]) continue;
                U32_Array *list = &ir->block_instructions[b];
                for (u32 k = 0; k < list->count; k++) {
                    u32 count = operands_of(ir, list->items[k], operand_list, 512);
                    for (u32 i = 0; i < count; i++) {
                        if (operand_list[i] < original && hoist_wanted(ir, operand_list[i])) reads[groups[operand_list[i]]]++;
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
                    bool b_value = op != IR_BRANCH && op != IR_RESULT && op != IR_RETURN && op != IR_JUMP && op != IR_PARAMETER && op != IR_CONSTANT && op != IR_DATA && op != IR_PROCEDURE && op != IR_SLOT && op != IR_CONVERT && op != IR_LOAD;
                    // hoisted can move the arrays of the values: its result goes to a
                    // local first, since C does not order the address of the left side
                    // against the call.
                    u32 copy = IR_NO_VALUE;
                    if (a_value) {
                        copy = hoisted(ir, ir->a[v], copies, chosen, groups);
                        ir->a[v] = copy;
                    }
                    if (b_value) {
                        copy = hoisted(ir, ir->b[v], copies, chosen, groups);
                        ir->b[v] = copy;
                    }
                    if (op == IR_SELECT) {
                        copy = hoisted(ir, ir->c[v], copies, chosen, groups);
                        ir->c[v] = copy;
                    }
                    if (op == IR_PHI || op == IR_CALL || op == IR_RETURN || op == IR_CALL_INDIRECT || op == IR_SYSCALL || op == IR_HOST) {
                        u32 at = ir->c[v];
                        for (u32 i = 0; at != IR_NO_VALUE && i < ir->extra.items[at]; i++) {
                            copy = hoisted(ir, ir->extra.items[at + 1 + i], copies, chosen, groups);
                            ir->extra.items[at + 1 + i] = copy;
                        }
                    }
                    list = &ir->block_instructions[b];
                }
            }
        }
        scratch_end(scratch);
    }
}

// The last removal of the values that nothing uses: the passes after the
// rounds leave some (the multiply of an index that an address took as its
// scale), and each one costs an instruction.
void dead_values_remove(Ir *ir) {
    Temp scratch = scratch_begin(&ir->arena, 1);
    // A slot that nothing reads: each use of its address is the destination
    // of a zeroing or of a store. Those writes go, and the slot with them.
    u32 n = ir->count;
    u8 *unread = ARENA_PUSH_ARRAY(scratch.arena, u8, n + 1);
    for (u32 v = 0; v < n; v++) unread[v] = ir->ops[v] == IR_SLOT;
    u32 operands[512];
    for (u32 block = 0; block < ir->block_count; block++) {
        U32_Array *list = &ir->block_instructions[block];
        for (u32 k = 0; k < list->count; k++) {
            u32 v = list->items[k];
            Ir_Op op = (Ir_Op)ir->ops[v];
            bool plain_write = op == IR_ZERO || (op == IR_STORE && !(ir->b2[v] & STORE_VOLATILE));
            u32 destination = plain_write ? operand(ir, ir->a[v]) : IR_NO_VALUE;
            u32 count = operands_of(ir, v, operands, 512);
            bool seen = false;
            for (u32 i = 0; i < count; i++) {
                u32 x = operands[i];
                if (x >= n || !unread[x]) continue;
                if (x == destination && !seen) seen = true;
                else unread[x] = 0;
            }
        }
    }
    for (u32 block = 0; block < ir->block_count; block++) {
        U32_Array *list = &ir->block_instructions[block];
        for (u32 k = 0; k < list->count; k++) {
            u32 v = list->items[k];
            Ir_Op op = (Ir_Op)ir->ops[v];
            bool plain_write = op == IR_ZERO || (op == IR_STORE && !(ir->b2[v] & STORE_VOLATILE));
            u32 destination = plain_write ? operand(ir, ir->a[v]) : IR_NO_VALUE;
            if (destination < n && unread[destination]) ir->ops[v] = IR_NOP;
        }
    }
    nops_remove(ir);
    dead_remove(ir, scratch.arena);
    ir_resolve_operands(ir);
    scratch_end(scratch);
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

static u32 vector_emit(Ir *ir, U32_Array *out, Arena *scratch, Ir_Op op, Ir_Type type, u32 block, u32 a, u32 b, u32 c, u8 b2) {
    u32 result = value_append(ir, op, type, block);
    ir->a[result] = a;
    ir->b[result] = b;
    ir->c[result] = c;
    ir->b2[result] = b2;
    u32_array_push(scratch, out, result);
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
            if ((op == IR_COPY && !(ir->b2[v] & COPY_VOLATILE) && ir->c[v] == 16) && (operand(ir, ir->a[v]) == slot || operand(ir, ir->b[v]) == slot)) continue;
            if (op == IR_ZERO && operand(ir, ir->a[v]) == slot && ir->c[v] == 16) continue;
            bool plain_access = (op == IR_LOAD && !(ir->b2[v] & LOAD_VOLATILE)) || (op == IR_STORE && !(ir->b2[v] & STORE_VOLATILE));
            if (plain_access && slot_offset(ir, slot, ir->a[v], &offset)) {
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
                u32 left = vector_emit(ir, &out, scratch.arena, IR_VECTOR_LOAD, IR_V128, block, operand(ir, ir->b[v]), IR_NO_VALUE, IR_NO_VALUE, 0);
                u32 right = vector_emit(ir, &out, scratch.arena, IR_VECTOR_LOAD, IR_V128, block, operand(ir, ir->c[v]), IR_NO_VALUE, IR_NO_VALUE, 0);
                u32 value = vector_emit(ir, &out, scratch.arena, IR_VECTOR_VALUE, IR_V128, block, left, right, ir->types[v], ir->b2[v]);
                vector_emit(ir, &out, scratch.arena, IR_VECTOR_STORE, IR_VOID, block, operand(ir, ir->a[v]), value, IR_NO_VALUE, 0);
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
                if (op == IR_COPY && !(ir->b2[v] & COPY_VOLATILE) && ir->c[v] == 16 && (operand(ir, ir->a[v]) == slot || operand(ir, ir->b[v]) == slot)) {
                    u32 value = vector_emit(ir, &out, scratch.arena, IR_VECTOR_LOAD, IR_V128, block, operand(ir, ir->b[v]), IR_NO_VALUE, IR_NO_VALUE, 0);
                    vector_emit(ir, &out, scratch.arena, IR_VECTOR_STORE, IR_VOID, block, operand(ir, ir->a[v]), value, IR_NO_VALUE, 0);
                } else if (op == IR_ZERO && operand(ir, ir->a[v]) == slot) {
                    u32 zero = value_append(ir, IR_CONSTANT, IR_V128, block);
                    vector_emit(ir, &out, scratch.arena, IR_VECTOR_STORE, IR_VOID, block, slot, zero, IR_NO_VALUE, 0);
                } else if (op == IR_LOAD && slot_offset(ir, slot, ir->a[v], &offset)) {
                    u32 whole = vector_emit(ir, &out, scratch.arena, IR_VECTOR_LOAD, IR_V128, block, slot, IR_NO_VALUE, IR_NO_VALUE, 0);
                    // The load becomes the extract, so its uses read the lane.
                    ir->ops[v] = IR_VECTOR_EXTRACT;
                    ir->a[v] = whole;
                    ir->b[v] = IR_NO_VALUE;
                    ir->c[v] = (u32)(offset / ir_size((Ir_Type)ir->types[v]));
                    u32_array_push(scratch.arena, &out, v);
                } else if (op == IR_STORE && slot_offset(ir, slot, ir->a[v], &offset)) {
                    u32 value = operand(ir, ir->b[v]);
                    u32 whole = vector_emit(ir, &out, scratch.arena, IR_VECTOR_LOAD, IR_V128, block, slot, IR_NO_VALUE, IR_NO_VALUE, 0);
                    u32 lane = (u32)(offset / ir_size((Ir_Type)ir->types[value]));
                    u32 inserted = vector_emit(ir, &out, scratch.arena, IR_VECTOR_INSERT, IR_V128, block, whole, value, lane, 0);
                    vector_emit(ir, &out, scratch.arena, IR_VECTOR_STORE, IR_VOID, block, slot, inserted, IR_NO_VALUE, 0);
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

// Whether the operand at a place of the list of a direct call is an argument
// in memory: the callee reads it as its parameter, and writes a copy of it
// when it takes its address (lower), so the call leaves its bytes unchanged.
static bool argument_in_memory(Ir *ir, Program *program, u32 call, u32 place) {
    bool result = false;
    if (ir->ops[call] == IR_CALL && !program->procedure_imports[ir->a[call]]) {
        Types *types = &program->types;
        u32 type = program->procedure_types[ir->a[call]];
        u32 shift = results_in_memory(types, type) ? 1 : 0;
        u32 index = place - shift;
        if (place >= shift && index < types->field_counts[type]) result = type_in_memory(types, types->field_types[types->field_firsts[type] + index]);
    }
    return result;
}

// The loads from the memory of a parameter that the body only reads: they
// give the same value everywhere and cannot trap, so they number and move as
// pure instructions. An address into that memory is the parameter, or one
// plus a constant. The lowering marks a parameter whose address the body
// never takes; this check keeps the mark only when each use of such an
// address is a plain load, a source of a copy, another such address, or the
// parameter itself as an argument in memory of a direct call.
// Gives, for each value, 1 for such a load.
static u8 *pure_loads_find(Ir *ir, Program *program, Arena *arena) {
    u32 n = ir->count;
    u8 *result = ARENA_PUSH_ARRAY(arena, u8, n + 1);
    u32 *roots = ARENA_PUSH_ARRAY(arena, u32, n + 1);
    u8 *escaped = ARENA_PUSH_ARRAY(arena, u8, n + 1);
    bool any = false;
    for (u32 v = 0; v < n; v++) {
        roots[v] = IR_NO_VALUE;
        if (ir->ops[v] == IR_PARAMETER && (ir->b2[v] & PARAMETER_IN_MEMORY)) {
            roots[v] = v;
            any = true;
        }
    }
    // The addresses: a chain of additions of constants, in any order of the values.
    bool changed = any;
    while (changed) {
        changed = false;
        for (u32 v = 0; v < n; v++) {
            if (ir->ops[v] != IR_ADD || roots[v] != IR_NO_VALUE || ir->blocks[v] == IR_NO_VALUE) continue;
            u32 a = operand(ir, ir->a[v]);
            u32 b = operand(ir, ir->b[v]);
            u32 root = IR_NO_VALUE;
            if (a < n && roots[a] != IR_NO_VALUE && b < n && ir->ops[b] == IR_CONSTANT) root = roots[a];
            if (b < n && roots[b] != IR_NO_VALUE && a < n && ir->ops[a] == IR_CONSTANT) root = roots[b];
            if (root != IR_NO_VALUE) {
                roots[v] = root;
                changed = true;
            }
        }
    }
    u32 operands[512];
    for (u32 block = 0; block < ir->block_count && any; block++) {
        U32_Array *list = &ir->block_instructions[block];
        for (u32 k = 0; k < list->count; k++) {
            u32 v = list->items[k];
            Ir_Op op = (Ir_Op)ir->ops[v];
            u32 count = operands_of(ir, v, operands, 512);
            for (u32 i = 0; i < count; i++) {
                u32 x = operands[i];
                if (x >= n || roots[x] == IR_NO_VALUE) continue;
                bool read = (op == IR_LOAD && !(ir->b2[v] & LOAD_VOLATILE) && operand(ir, ir->a[v]) == x) ||
                            (op == IR_VECTOR_LOAD && operand(ir, ir->a[v]) == x) ||
                            (op == IR_COPY && operand(ir, ir->b[v]) == x && operand(ir, ir->a[v]) != x) ||
                            (op == IR_ADD && roots[v] != IR_NO_VALUE) || op == IR_CALL;
                if (!read) escaped[roots[x]] = 1;
            }
            if (op == IR_CALL) {
                // The arguments, at their places: only the parameter itself,
                // as an argument in memory, leaves the memory unchanged.
                u32 list = ir->c[v];
                for (u32 i = 0; i < ir->extra.items[list]; i++) {
                    u32 x = operand(ir, ir->extra.items[list + 1 + i]);
                    if (x < n && roots[x] != IR_NO_VALUE && (roots[x] != x || !argument_in_memory(ir, program, v, i))) escaped[roots[x]] = 1;
                }
            }
        }
    }
    for (u32 v = 0; v < n && any; v++) {
        if (ir->ops[v] != IR_LOAD || (ir->b2[v] & LOAD_VOLATILE)) continue;
        u32 address = operand(ir, ir->a[v]);
        // An index can pass the memory of the parameter: such a load stays where it is.
        if (address < n && roots[address] != IR_NO_VALUE && !escaped[roots[address]] && ir->c[v] == IR_NO_VALUE) result[v] = 1;
    }
    return result;
}

// Each constant is a value of its own, so an operand that is a constant
// counts by its type and its bits: "add v0, 8" twice reads two constants 8.
static u32 operand_hash(Ir *ir, u32 value) {
    u32 x = operand(ir, value);
    u32 result = x;
    if (x != IR_NO_VALUE && ir->ops[x] == IR_CONSTANT) {
        u64 bits = (u64)ir->constants[x];
        result = ((u32)bits ^ (u32)(bits >> 32) ^ ((u32)ir->types[x] << 24)) | 0x80000000u;
    }
    return result;
}

static bool operand_same(Ir *ir, u32 first, u32 second) {
    u32 x = operand(ir, first);
    u32 y = operand(ir, second);
    bool result = x == y;
    if (!result && x != IR_NO_VALUE && y != IR_NO_VALUE && ir->ops[x] == IR_CONSTANT && ir->ops[y] == IR_CONSTANT) {
        result = ir->types[x] == ir->types[y] && ir->constants[x] == ir->constants[y];
    }
    return result;
}

static bool numbering_c_operand(Ir_Op op) {
    return op == IR_SELECT;
}

static u32 numbering_hash(Ir *ir, u32 v) {
    u32 hash = ir->ops[v] * 0x9E3779B1u;
    hash = (hash ^ ir->types[v]) * 0x85EBCA6Bu;
    hash = (hash ^ ir->b2[v]) * 0xC2B2AE35u;
    hash = (hash ^ operand_hash(ir, ir->a[v])) * 0x9E3779B1u;
    hash = (hash ^ operand_hash(ir, ir->b[v])) * 0x85EBCA6Bu;
    u32 c = numbering_c_operand((Ir_Op)ir->ops[v]) ? operand_hash(ir, ir->c[v]) : ir->c[v];
    hash = (hash ^ c) * 0xC2B2AE35u;
    return hash ^ (hash >> 16);
}

static bool numbering_equal(Ir *ir, u32 v, u32 w) {
    bool c_operand = numbering_c_operand((Ir_Op)ir->ops[v]);
    bool same_c = c_operand ? operand_same(ir, ir->c[v], ir->c[w]) : ir->c[v] == ir->c[w];
    return ir->ops[v] == ir->ops[w] && ir->types[v] == ir->types[w] && ir->b2[v] == ir->b2[w] && ir->constants[v] == ir->constants[w] &&
           operand_same(ir, ir->a[v], ir->a[w]) && operand_same(ir, ir->b[v], ir->b[w]) && same_c;
}

void values_number(Ir *ir, Program *program) {
    if (ir->block_count > 0 && ir->block_count <= DOMINATORS_BLOCKS_MOST) {
        Temp scratch = scratch_begin(&ir->arena, 1);
        Dominators d;
        dominators_compute(ir, scratch.arena, &d);
        u8 *pure_loads = pure_loads_find(ir, program, scratch.arena);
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
                if (!numbered_op((Ir_Op)ir->ops[v]) && !pure_loads[v]) continue;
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

void invariants_hoist(Ir *ir, Program *program) {
    if (ir->block_count > 1 && ir->block_count <= DOMINATORS_BLOCKS_MOST) {
        Temp scratch = scratch_begin(&ir->arena, 1);
        Dominators d;
        dominators_compute(ir, scratch.arena, &d);
        u8 *pure_loads = pure_loads_find(ir, program, scratch.arena);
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
                    bool invariant = (numbered_op((Ir_Op)ir->ops[v]) || pure_loads[v]) && moved < INVARIANTS_MOST;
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

// The address of a load or a store that is a word plus a constant becomes
// the word, with the constant as the displacement of the instruction: x86
// adds it for free, and the addition no longer holds a register. Only
// additions of 64 bits: a narrower one wraps at its width.
// An addition of 64 bits of a value and a constant that fits a displacement:
// gives the value and adds the constant, else IR_NO_VALUE.
static u32 constant_peel(Ir *ir, u32 address, i64 *displacement) {
    u32 result = IR_NO_VALUE;
    if (address < ir->count && ir->ops[address] == IR_ADD && ir->types[address] == IR_64) {
        u32 a = operand(ir, ir->a[address]);
        u32 b = operand(ir, ir->b[address]);
        u32 base = IR_NO_VALUE;
        i64 added = 0;
        if (b < ir->count && ir->ops[b] == IR_CONSTANT && a < ir->count && ir->ops[a] != IR_CONSTANT) {
            base = a;
            added = ir->constants[b];
        } else if (a < ir->count && ir->ops[a] == IR_CONSTANT && b < ir->count && ir->ops[b] != IR_CONSTANT) {
            base = b;
            added = ir->constants[a];
        }
        i64 sum = *displacement + added;
        if (base != IR_NO_VALUE && added >= -0x40000000LL && added <= 0x40000000LL && sum >= -0x40000000LL && sum <= 0x40000000LL) {
            result = base;
            *displacement = sum;
        }
    }
    return result;
}

// The scale of an index: a product of 64 bits by 1, 2, 4 or 8 gives its
// other operand and the power of 2, else IR_NO_VALUE.
static u32 index_scaled(Ir *ir, u32 value, u32 *scale) {
    u32 result = IR_NO_VALUE;
    if (value < ir->count && ir->ops[value] == IR_MULTIPLY && ir->types[value] == IR_64) {
        u32 a = operand(ir, ir->a[value]);
        u32 b = operand(ir, ir->b[value]);
        if (a < ir->count && ir->ops[a] == IR_CONSTANT && b < ir->count && ir->ops[b] != IR_CONSTANT) {
            u32 swapped = a;
            a = b;
            b = swapped;
        }
        if (b < ir->count && ir->ops[b] == IR_CONSTANT && a < ir->count && ir->ops[a] != IR_CONSTANT) {
            i64 factor = ir->constants[b];
            u32 power = factor == 1 ? 0 : factor == 2 ? 1 : factor == 4 ? 2 : factor == 8 ? 3 : 4;
            if (power < 4) {
                result = a;
                *scale = power;
            }
        }
    }
    return result;
}

// The rotation of x right by n, a constant from 1 to W - 1, when the two
// shifts are the logical x >> n and x << (W - n) of one x, of 32 or 64 bits:
// gives the right shift, else IR_NO_VALUE.
static u32 rotation_of(Ir *ir, u32 v, u32 x, u32 y) {
    u32 result = IR_NO_VALUE;
    bool shifts = x < ir->count && y < ir->count && ir->ops[x] == IR_SHIFT_RIGHT && ir->b2[x] == 0 && ir->ops[y] == IR_SHIFT_LEFT;
    u32 width = shifts ? ir->c[x] : 0;
    Ir_Type type = (Ir_Type)ir->types[v];
    bool sized = shifts && ir->c[y] == width && (width == 32 || width == 64) && ir_size(type) * 8 == width && ir->types[x] == type &&
                 ir->types[y] == type && (type == IR_U32 || type == IR_64);
    u32 right = sized ? operand(ir, ir->b[x]) : IR_NO_VALUE;
    u32 left = sized ? operand(ir, ir->b[y]) : IR_NO_VALUE;
    if (sized && operand(ir, ir->a[x]) == operand(ir, ir->a[y]) && is_constant(ir, right) && is_constant(ir, left)) {
        i64 n = ir->constants[right];
        if (n > 0 && n < (i64)width && ir->constants[left] == (i64)width - n) result = x;
    }
    return result;
}

// x >> n | x << (W - n) is a rotation: one ror. The bits of the two shifts
// are apart, so a xor or an add of them is the same rotation.
void rotations_fold(Ir *ir) {
    bool changed = false;
    for (u32 block = 0; block < ir->block_count; block++) {
        U32_Array *list = &ir->block_instructions[block];
        for (u32 k = 0; k < list->count; k++) {
            u32 v = list->items[k];
            Ir_Op op = (Ir_Op)ir->ops[v];
            if (op != IR_OR && op != IR_XOR && op != IR_ADD) continue;
            u32 a = operand(ir, ir->a[v]);
            u32 b = operand(ir, ir->b[v]);
            u32 right = rotation_of(ir, v, a, b);
            if (right == IR_NO_VALUE) right = rotation_of(ir, v, b, a);
            if (right != IR_NO_VALUE) {
                ir->ops[v] = IR_ROTATE;
                ir->a[v] = operand(ir, ir->a[right]);
                ir->b[v] = operand(ir, ir->b[right]);
                ir->c[v] = ir->c[right];
                ir->b2[v] = 0;
                changed = true;
            }
        }
    }
    if (changed) {
        Temp scratch = scratch_begin(&ir->arena, 1);
        dead_remove(ir, scratch.arena);
        ir_resolve_operands(ir);
        scratch_end(scratch);
    }
}

void addresses_fold(Ir *ir) {
    Temp scratch = scratch_begin(&ir->arena, 1);
    bool folded = false;
    for (u32 block = 0; block < ir->block_count; block++) {
        U32_Array *list = &ir->block_instructions[block];
        for (u32 k = 0; k < list->count; k++) {
            u32 v = list->items[k];
            if ((ir->ops[v] != IR_LOAD && ir->ops[v] != IR_STORE) || ir->c[v] != IR_NO_VALUE) continue;
            u32 address = operand(ir, ir->a[v]);
            i64 displacement = ir->constants[v];
            u32 index = IR_NO_VALUE;
            u32 scale = 0;
            u32 peeled = constant_peel(ir, address, &displacement);
            while (peeled != IR_NO_VALUE) {
                address = peeled;
                peeled = constant_peel(ir, address, &displacement);
            }
            // base + index * scale, where each one is no constant: the
            // product goes into the instruction, or else the second operand
            // of the addition is the index.
            if (address < ir->count && ir->ops[address] == IR_ADD && ir->types[address] == IR_64) {
                u32 a = operand(ir, ir->a[address]);
                u32 b = operand(ir, ir->b[address]);
                bool values = a < ir->count && b < ir->count && ir->ops[a] != IR_CONSTANT && ir->ops[b] != IR_CONSTANT;
                u32 scaled_b = values ? index_scaled(ir, b, &scale) : IR_NO_VALUE;
                u32 scaled_a = values && scaled_b == IR_NO_VALUE ? index_scaled(ir, a, &scale) : IR_NO_VALUE;
                if (scaled_b != IR_NO_VALUE) {
                    address = a;
                    index = scaled_b;
                } else if (scaled_a != IR_NO_VALUE) {
                    address = b;
                    index = scaled_a;
                } else if (values) {
                    address = a;
                    index = b;
                    scale = 0;
                }
                peeled = index != IR_NO_VALUE ? constant_peel(ir, address, &displacement) : IR_NO_VALUE;
                while (peeled != IR_NO_VALUE) {
                    address = peeled;
                    peeled = constant_peel(ir, address, &displacement);
                }
            }
            if (address != operand(ir, ir->a[v]) || index != IR_NO_VALUE) {
                ir->a[v] = address;
                ir->c[v] = index;
                ir->constants[v] = displacement;
                ir->b2[v] = (u8)((ir->b2[v] & LOAD_VOLATILE) | (scale << ADDRESS_SCALE_SHIFT));
                folded = true;
            }
        }
    }
    if (folded) dead_remove(ir, scratch.arena);
    scratch_end(scratch);
}

// Redundant loads (release): a load takes the value of an earlier access of
// the same address (the same base, index, scale, displacement and type): a
// load, or a store of a value of that type, whose block dominates its own.
// No instruction on a path from that access to the load may write the
// address: a store that may meet it, a call, an atomic, a copy, a fence, a
// volatile load, any other write to memory. A path that passes the block of
// the access again runs the access again, so it does not count. The swap of
// a partition then reuses the values that its scans loaded.
#define LOADS_FORWARD_BLOCKS_MOST 1024
#define LOADS_FORWARD_DEPTH_MOST 32

typedef struct Access_Key {
    u32 base;
    u32 index;
    u32 scale;
    i64 displacement;
    u8 type;
} Access_Key;

// The key of a load or a store, by a pointer: a struct by value is a form
// that the two compilers of the compiler need not agree on.
static void access_key(Ir *ir, u32 v, Access_Key *key) {
    key->base = operand(ir, ir->a[v]);
    key->index = ir->c[v] == IR_NO_VALUE ? IR_NO_VALUE : operand(ir, ir->c[v]);
    key->scale = ir->b2[v] >> ADDRESS_SCALE_SHIFT;
    key->displacement = ir->constants[v];
    key->type = ir->ops[v] == IR_LOAD ? ir->types[v] : ir->types[operand(ir, ir->b[v])];
}

static bool access_same(const Access_Key *x, const Access_Key *y) {
    return x->base == y->base && x->index == y->index && x->scale == y->scale && x->displacement == y->displacement && x->type == y->type;
}

// Two accesses that never meet: the same base, index and scale with byte
// ranges apart, or two different stack slots.
static bool access_apart(Ir *ir, const Access_Key *x, const Access_Key *y) {
    bool result = false;
    i64 x_width = (i64)ir_size((Ir_Type)x->type);
    i64 y_width = (i64)ir_size((Ir_Type)y->type);
    if (x->base == y->base && x->index == y->index && x->scale == y->scale) {
        result = x->displacement + x_width <= y->displacement || y->displacement + y_width <= x->displacement;
    } else if (x->base != y->base && x->base < ir->count && y->base < ir->count && ir->ops[x->base] == IR_SLOT && ir->ops[y->base] == IR_SLOT) {
        result = true;
    }
    return result;
}

// The private slots: each use of the address of the slot is the address of
// a load or a store of the slot itself, or an argument in memory of a direct
// call, which the callee only reads. No pointer can then reach the slot: only
// its own stores write it, and no call does. Gives 1 for each such slot.
static u8 *private_slots_find(Ir *ir, Program *program, Arena *arena) {
    u32 n = ir->count;
    u8 *result = ARENA_PUSH_ARRAY(arena, u8, n + 1);
    for (u32 v = 0; v < n; v++) result[v] = ir->ops[v] == IR_SLOT;
    u32 operands[512];
    for (u32 block = 0; block < ir->block_count; block++) {
        U32_Array *list = &ir->block_instructions[block];
        for (u32 k = 0; k < list->count; k++) {
            u32 v = list->items[k];
            Ir_Op op = (Ir_Op)ir->ops[v];
            if (op == IR_CALL || op == IR_CALL_INDIRECT || op == IR_RETURN || op == IR_SYSCALL || op == IR_HOST || op == IR_PHI) {
                bool direct = op == IR_CALL;
                u32 arguments = ir->c[v];
                for (u32 i = 0; arguments != IR_NO_VALUE && i < ir->extra.items[arguments]; i++) {
                    u32 x = operand(ir, ir->extra.items[arguments + 1 + i]);
                    if (x < n && ir->ops[x] == IR_SLOT && !(direct && argument_in_memory(ir, program, v, i))) result[x] = 0;
                }
                if (op == IR_CALL_INDIRECT) {
                    u32 x = operand(ir, ir->a[v]);
                    if (x < n && ir->ops[x] == IR_SLOT) result[x] = 0;
                    x = ir->b[v] == IR_NO_VALUE ? IR_NO_VALUE : operand(ir, ir->b[v]);
                    if (x < n && ir->ops[x] == IR_SLOT) result[x] = 0;
                }
                continue;
            }
            bool addressed = (op == IR_LOAD && !(ir->b2[v] & LOAD_VOLATILE)) ||
                             (op == IR_STORE && !(ir->b2[v] & STORE_VOLATILE)) ||
                             op == IR_VECTOR_LOAD || op == IR_VECTOR_STORE;
            u32 address = addressed ? operand(ir, ir->a[v]) : IR_NO_VALUE;
            u32 count = operands_of(ir, v, operands, 512);
            u32 seen_address = 0;
            for (u32 i = 0; i < count; i++) {
                u32 x = operands[i];
                if (x >= n || ir->ops[x] != IR_SLOT) continue;
                // The address operand once; any other place of the slot is an escape.
                if (x == address && seen_address == 0) seen_address = 1;
                else result[x] = 0;
            }
        }
    }
    return result;
}

// Whether the instruction may write the memory of the key. A private slot
// meets only the stores to itself.
static bool access_clobbers(Ir *ir, u32 w, const Access_Key *key, const u8 *private_slots) {
    Ir_Op op = (Ir_Op)ir->ops[w];
    bool result = false;
    bool private_key = key->base < ir->count && private_slots[key->base];
    if (private_key) {
        if (op == IR_STORE) {
            Access_Key written;
            access_key(ir, w, &written);
            result = (ir->b2[w] & STORE_VOLATILE) != 0 || (written.base == key->base && !access_apart(ir, &written, key));
        } else if (op == IR_VECTOR_STORE) {
            result = operand(ir, ir->a[w]) == key->base;
        } else if (op == IR_FENCE || op == IR_ATOMIC || (op == IR_LOAD && (ir->b2[w] & LOAD_VOLATILE))) {
            result = true;
        }
    } else if (op == IR_STORE) {
        // A store to a private slot reaches no other memory; a volatile store
        // acts as a barrier.
        Access_Key written;
        access_key(ir, w, &written);
        bool private_store = written.base < ir->count && private_slots[written.base];
        result = (ir->b2[w] & STORE_VOLATILE) != 0 || (!private_store && !access_apart(ir, &written, key));
    } else if (op == IR_LOAD) {
        result = (ir->b2[w] & LOAD_VOLATILE) != 0;
    } else if (op == IR_BOUNDS || op == IR_JUMP || op == IR_BRANCH || op == IR_RETURN || op == IR_TRAP || op == IR_DIVIDE ||
               op == IR_REMAINDER || op == IR_PARAMETER) {
        result = false;
    } else {
        result = has_effect(op);
    }
    return result;
}

static bool block_clobbers(Ir *ir, u32 block, u32 from, u32 to, const Access_Key *key, const u8 *private_slots) {
    U32_Array *list = &ir->block_instructions[block];
    bool result = false;
    for (u32 k = from; k < to && k < list->count && !result; k++) result = access_clobbers(ir, list->items[k], key, private_slots);
    return result;
}

void loads_forward(Ir *ir, Program *program) {
    u32 blocks = ir->block_count;
    if (blocks > 0 && blocks <= LOADS_FORWARD_BLOCKS_MOST) {
        Temp scratch = scratch_begin(&ir->arena, 1);
        u8 *private_slots = private_slots_find(ir, program, scratch.arena);
        Dominators d;
        dominators_compute(ir, scratch.arena, &d);
        u32 *forward = ARENA_PUSH_ARRAY(scratch.arena, u32, blocks + 1);  // stamps
        u32 *backward = ARENA_PUSH_ARRAY(scratch.arena, u32, blocks + 1);
        u32 *stack = ARENA_PUSH_ARRAY(scratch.arena, u32, blocks + 1);
        u32 stamp = 0;
        bool any = false;
        for (u32 i = 0; i < d.count; i++) {
            u32 block = d.order[i];
            U32_Array *list = &ir->block_instructions[block];
            for (u32 k = 0; k < list->count; k++) {
                u32 load = list->items[k];
                if (ir->ops[load] != IR_LOAD || (ir->b2[load] & LOAD_VOLATILE)) continue;
                Access_Key key;
                access_key(ir, load, &key);
                // Up the dominators: the latest access of the key, unless a
                // write to it comes first.
                u32 found = IR_NO_VALUE;
                u32 found_block = IR_NO_VALUE;
                u32 found_place = 0;
                bool stopped = false;
                u32 at = block;
                u32 end = k;
                for (u32 depth = 0; depth < LOADS_FORWARD_DEPTH_MOST && at != IR_NO_VALUE && found == IR_NO_VALUE && !stopped; depth++) {
                    U32_Array *own = &ir->block_instructions[at];
                    for (u32 j = end; j > 0 && found == IR_NO_VALUE && !stopped; j--) {
                        u32 w = own->items[j - 1];
                        Ir_Op op = (Ir_Op)ir->ops[w];
                        bool same = (op == IR_LOAD && !(ir->b2[w] & LOAD_VOLATILE)) || (op == IR_STORE && !(ir->b2[w] & STORE_VOLATILE));
                        Access_Key other;
                        if (same) access_key(ir, w, &other);
                        if (same && access_same(&other, &key)) {
                            found = w;
                            found_block = at;
                            found_place = j - 1;
                        } else if (access_clobbers(ir, w, &key, private_slots)) {
                            stopped = true;
                        }
                    }
                    if (found == IR_NO_VALUE && !stopped) {
                        u32 up = d.idom[at];
                        at = up == at ? IR_NO_VALUE : up;
                        end = at == IR_NO_VALUE ? 0 : ir->block_instructions[at].count;
                    }
                }
                bool clean = found != IR_NO_VALUE;
                if (clean && found_block != block) {
                    // The blocks between: reached from the access without
                    // passing its block again, and reaching the load the same way.
                    stamp++;
                    u32 depth_stack = 0;
                    u32 targets[2];
                    u32 count = successors_of(ir, found_block, targets);
                    for (u32 t = 0; t < count; t++) {
                        if (targets[t] != found_block && forward[targets[t]] != stamp) {
                            forward[targets[t]] = stamp;
                            stack[depth_stack++] = targets[t];
                        }
                    }
                    while (depth_stack > 0) {
                        u32 b = stack[--depth_stack];
                        count = successors_of(ir, b, targets);
                        for (u32 t = 0; t < count; t++) {
                            if (targets[t] != found_block && forward[targets[t]] != stamp) {
                                forward[targets[t]] = stamp;
                                stack[depth_stack++] = targets[t];
                            }
                        }
                    }
                    U32_Array *predecessors = &ir->block_predecessors[block];
                    for (u32 p = 0; p < predecessors->count; p++) {
                        u32 b = predecessors->items[p];
                        if (b != found_block && backward[b] != stamp) {
                            backward[b] = stamp;
                            stack[depth_stack++] = b;
                        }
                    }
                    while (depth_stack > 0) {
                        u32 b = stack[--depth_stack];
                        U32_Array *from = &ir->block_predecessors[b];
                        for (u32 p = 0; p < from->count; p++) {
                            u32 c = from->items[p];
                            if (c != found_block && backward[c] != stamp) {
                                backward[c] = stamp;
                                stack[depth_stack++] = c;
                            }
                        }
                    }
                    // The rest of the block of the access, the start of the
                    // block of the load, and each block between, whole.
                    U32_Array *found_list = &ir->block_instructions[found_block];
                    if (block_clobbers(ir, found_block, found_place + 1, found_list->count, &key, private_slots)) clean = false;
                    if (clean && block_clobbers(ir, block, 0, k, &key, private_slots)) clean = false;
                    for (u32 b = 0; b < blocks && clean; b++) {
                        if (forward[b] == stamp && backward[b] == stamp && block_clobbers(ir, b, 0, ir->block_instructions[b].count, &key, private_slots)) clean = false;
                    }
                }
                if (clean) {
                    u32 value = ir->ops[found] == IR_LOAD ? found : operand(ir, ir->b[found]);
                    replace(ir, load, value);
                    any = true;
                }
            }
        }
        if (any) {
            nops_remove(ir);
            ir_resolve_operands(ir);
        }
        scratch_end(scratch);
    }
}
