// The passes of the release mode over the SSA IR of one procedure
// (src/md/infrastructure/compiler_architecture.md, "The optimisations"):
// the folding and the propagation of constants, the branches on constants,
// the blocks that no edge reaches, and the values that nothing uses.
#include "ir.h"

#define ROUNDS_MOST 8

static bool is_float(Ir_Type type) {
    return type == IR_F32 || type == IR_F64;
}

static u32 operand(Ir *ir, u32 value) {
    return ir_operand(ir, value);
}

static bool is_constant(Ir *ir, u32 value) {
    return ir_is_constant(ir, value);
}

static void make_constant(Ir *ir, u32 v, i64 value) {
    ir->ops[v] = IR_CONSTANT;
    ir->constants[v] = ir_canonical((Ir_Type)ir->types[v], value);
    ir->a[v] = IR_NO_VALUE;
    ir->b[v] = IR_NO_VALUE;
    ir->c[v] = IR_NO_VALUE;
}

// The value v stands for x from now on: its uses read x.
static void replace(Ir *ir, u32 v, u32 x) {
    ir->ops[v] = IR_NOP;
    ir->replacements[v] = x;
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
    return ir_terminator(ir, block);
}

static bool is_adjacent_add(Ir *ir, u32 sum, u32 base) {
    bool result = false;
    if (sum < ir->count) {
        if (ir->ops[sum] == IR_ADD) {
            u32 x = operand(ir, ir->a[sum]);
            u32 y = operand(ir, ir->b[sum]);
            if (x == base && is_constant(ir, y) && (ir->constants[y] == 1 || ir->constants[y] == -1)) result = true;
            if (y == base && is_constant(ir, x) && (ir->constants[x] == 1 || ir->constants[x] == -1)) result = true;
        } else if (ir->ops[sum] == IR_SUBTRACT) {
            u32 x = operand(ir, ir->a[sum]);
            u32 y = operand(ir, ir->b[sum]);
            if (x == base && is_constant(ir, y) && (ir->constants[y] == 1 || ir->constants[y] == -1)) result = true;
        }
    }
    return result;
}

static bool known_multiple_of_power(Ir *ir, u32 a, u32 power) {
    bool result = false;
    if (a < ir->count && power >= 1 && power < 63) {
        u64 mask = ((u64)1 << power) - 1;
        if (ir->ops[a] == IR_MULTIPLY) {
            u32 x = operand(ir, ir->a[a]);
            u32 y = operand(ir, ir->b[a]);
            if (is_constant(ir, x) && (((u64)ir->constants[x]) & mask) == 0) result = true;
            else if (is_constant(ir, y) && (((u64)ir->constants[y]) & mask) == 0) result = true;
            else if (power == 1 && (is_adjacent_add(ir, x, y) || is_adjacent_add(ir, y, x))) result = true;
        } else if (ir->ops[a] == IR_SHIFT_LEFT) {
            u32 y = operand(ir, ir->b[a]);
            if (is_constant(ir, y) && ir->constants[y] >= (i64)power && ir->constants[y] < 64) result = true;
        } else if (ir->ops[a] == IR_AND) {
            u32 x = operand(ir, ir->a[a]);
            u32 y = operand(ir, ir->b[a]);
            if (is_constant(ir, x) && (((u64)ir->constants[x]) & mask) == 0) result = true;
            else if (is_constant(ir, y) && (((u64)ir->constants[y]) & mask) == 0) result = true;
        }
    }
    return result;
}

// A division or a remainder by a power of 2 of at least 2: an unsigned one
// is a shift or an and; a signed division of 64 bits adds 2^k - 1 to a
// negative dividend first, then shifts, which rounds toward zero as idiv
// (unless the dividend is already a multiple of 2^k, where the shift alone is
// exact). A narrower signed one keeps its division: its logical shift would
// see the sign bits above its width. Gives whether v changed.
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
        u32 constant = ir_constant_new(ir, type, op == IR_DIVIDE ? (i64)power : (i64)(divisor - 1));
        ir->ops[v] = op == IR_DIVIDE ? IR_SHIFT_RIGHT : IR_AND;
        ir->b[v] = constant;
        ir->c[v] = op == IR_DIVIDE ? width : IR_NO_VALUE;
        ir->b2[v] = 0;
        result = true;
    } else if (exact && is_signed && op == IR_DIVIDE && type == IR_64 && power < 63 && known_multiple_of_power(ir, a, power)) {
        u32 power_constant = ir_constant_new(ir, type, (i64)power);
        ir->ops[v] = IR_SHIFT_RIGHT;
        ir->a[v] = a;
        ir->b[v] = power_constant;
        ir->c[v] = 64;
        ir->b2[v] = 1;
        result = true;
    } else if (exact && is_signed && op == IR_DIVIDE && type == IR_64 && power < 63) {
        u32 sign = ir_value_new(ir, IR_SHIFT_RIGHT, type, block);
        u32 sixty_three = ir_constant_new(ir, type, 63);
        ir->a[sign] = a;
        ir->b[sign] = sixty_three;
        ir->c[sign] = 64;
        ir->b2[sign] = 1;
        u32 bias = ir_value_new(ir, IR_SHIFT_RIGHT, type, block);
        u32 shift = ir_constant_new(ir, type, (i64)(64 - power));
        ir->a[bias] = sign;
        ir->b[bias] = shift;
        ir->c[bias] = 64;
        u32 sum = ir_value_new(ir, IR_ADD, type, block);
        ir->a[sum] = a;
        ir->b[sum] = bias;
        ir_insert_before(ir, block, place, sum);
        ir_insert_before(ir, block, place, bias);
        ir_insert_before(ir, block, place, sign);
        u32 power_constant = ir_constant_new(ir, type, (i64)power);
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
                // Canonicalize commutative integer ops so constants sit on the right:
                // enables 0*x, 0+x, 1*x, 0&x, 0|x, 0^x folding and x86 immediate encoding.
                bool commutes = op == IR_ADD || op == IR_MULTIPLY || op == IR_AND || op == IR_OR || op == IR_XOR;
                if (commutes && is_constant(ir, a) && !is_constant(ir, b)) {
                    u32 swapped = a;
                    a = b;
                    b = swapped;
                    ir->a[v] = a;
                    ir->b[v] = b;
                    changed = true;
                }
                i64 value;
                if (is_constant(ir, a) && is_constant(ir, b) && ir_fold_binary(op, type, ir->c[v], is_signed, ir->constants[a], ir->constants[b], &value)) {
                    make_constant(ir, v, value);
                    changed = true;
                } else if (a == b && a < ir->count) {
                    if (op == IR_EQUAL || op == IR_LESS_EQUAL || op == IR_GREATER_EQUAL) {
                        make_constant(ir, v, 1);
                        changed = true;
                    } else if (op == IR_NOT_EQUAL || op == IR_LESS || op == IR_GREATER || op == IR_SUBTRACT || op == IR_XOR) {
                        make_constant(ir, v, 0);
                        changed = true;
                    } else if ((op == IR_AND || op == IR_OR) && ir->types[a] == type) {
                        replace(ir, v, a);
                        changed = true;
                    }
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
                        u32 constant = ir_constant_new(ir, IR_64, mask);
                        ir->ops[v] = IR_AND;
                        ir->a[v] = operand(ir, ir->a[a]);
                        ir->b[v] = constant;
                        ir->c[v] = IR_NO_VALUE;
                        ir->b2[v] = 0;
                        changed = true;
                    }
                } else if (op == IR_MULTIPLY && is_constant(ir, b) && ir->constants[b] == 1 && ir->types[a] != type) {
                    ir->ops[v] = IR_CONVERT;
                    ir->b[v] = IR_NO_VALUE;
                    ir->c[v] = IR_NO_VALUE;
                    ir->b2[v] = 0;
                    changed = true;
                } else if (op == IR_SUBTRACT && a < ir->count && ir->ops[a] == IR_ADD && ir->types[a] == type) {
                    u32 x = operand(ir, ir->a[a]);
                    u32 y = operand(ir, ir->b[a]);
                    u32 xu = (x < ir->count && ir->ops[x] == IR_CONVERT && !is_float((Ir_Type)ir->types[operand(ir, ir->a[x])])) ? operand(ir, ir->a[x]) : x;
                    u32 yu = (y < ir->count && ir->ops[y] == IR_CONVERT && !is_float((Ir_Type)ir->types[operand(ir, ir->a[y])])) ? operand(ir, ir->a[y]) : y;
                    u32 bu = (b < ir->count && ir->ops[b] == IR_CONVERT && !is_float((Ir_Type)ir->types[operand(ir, ir->a[b])])) ? operand(ir, ir->a[b]) : b;
                    if ((x == b || xu == b || xu == bu) && ir->types[y] == type) {
                        replace(ir, v, y);
                        changed = true;
                    } else if ((y == b || yu == b || yu == bu) && ir->types[x] == type) {
                        replace(ir, v, x);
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
            } else if (op == IR_MULTIPLY_HIGH && ((is_constant(ir, a) && ir->constants[a] == 0) || (is_constant(ir, b) && ir->constants[b] == 0))) {
                make_constant(ir, v, 0);
                changed = true;
            } else if (op == IR_BYTE_SWAP && is_constant(ir, a)) {
                u32 bytes = ir->c[v] / 8;
                u64 src = (u64)ir->constants[a];
                u64 swapped = 0;
                for (u32 bi = 0; bi < bytes; bi++) swapped |= ((src >> (8 * bi)) & 0xFFu) << (8 * (bytes - 1 - bi));
                make_constant(ir, v, (i64)swapped);
                changed = true;
            } else if ((op == IR_CTZ || op == IR_CLZ) && is_constant(ir, a)) {
                u32 width = ir->c[v];
                u64 mask = width == 64 ? ~(u64)0 : ((u64)1 << width) - 1;
                u64 val = (u64)ir->constants[a] & mask;
                u32 count = 0;
                if (op == IR_CTZ) {
                    while (count < width && ((val >> count) & 1u) == 0) count++;
                } else {
                    while (count < width && ((val >> (width - 1 - count)) & 1u) == 0) count++;
                }
                make_constant(ir, v, (i64)count);
                changed = true;
            } else if ((op == IR_NEGATE || op == IR_NOT) && !floats && is_constant(ir, a)) {
                i64 x = ir->constants[a];
                make_constant(ir, v, op == IR_NEGATE ? (i64)(0 - (u64)x) : ~x);
                changed = true;
            } else if (op == IR_CONVERT && !floats && is_constant(ir, a)) {
                make_constant(ir, v, ir->constants[a]);
                changed = true;
            } else if (op == IR_CONVERT && !is_constant(ir, a) && ir->types[a] == type) {
                replace(ir, v, a);
                changed = true;
            } else if (op == IR_CONVERT && !floats && convert_round_trip(ir, v, a) != IR_NO_VALUE) {
                replace(ir, v, convert_round_trip(ir, v, a));
                changed = true;
            } else if (op == IR_BITCAST) {
                if (is_constant(ir, a)) {
                    i64 bits = type == IR_F32 ? (i64)(u32)ir->constants[a] : ir->constants[a];
                    make_constant(ir, v, bits);
                    changed = true;
                } else if (a < ir->count && ir->types[a] == type) {
                    replace(ir, v, a);
                    changed = true;
                } else if (a < ir->count && ir->ops[a] == IR_BITCAST && ir_size((Ir_Type)ir->types[a]) == ir_size(type)) {
                    u32 inner = operand(ir, ir->a[a]);
                    if (inner < ir->count && ir->types[inner] == type) {
                        replace(ir, v, inner);
                        changed = true;
                    }
                }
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
            } else if (op == IR_VECTOR_EXTRACT) {
                // Forward an extract through a chain of inserts, a broadcast, or a zero vector.
                u32 vec = a;
                u32 lane = ir->c[v];
                u64 size = ir_size(type);
                while (vec != IR_NO_VALUE) {
                    if (ir->ops[vec] == IR_VECTOR_INSERT) {
                        u32 inserted = operand(ir, ir->b[vec]);
                        if (ir_size((Ir_Type)ir->types[inserted]) != size) break;
                        if (ir->c[vec] == lane) {
                            if (ir->types[inserted] == (u8)type) {
                                replace(ir, v, inserted);
                                changed = true;
                            }
                            break;
                        }
                        vec = operand(ir, ir->a[vec]);
                    } else if (ir->ops[vec] == IR_VECTOR_BROADCAST) {
                        u32 scalar = operand(ir, ir->a[vec]);
                        if (ir->types[scalar] == (u8)type) {
                            replace(ir, v, scalar);
                            changed = true;
                        }
                        break;
                    } else if (ir->ops[vec] == IR_CONSTANT && !is_float(type)) {
                        make_constant(ir, v, 0);
                        changed = true;
                        break;
                    } else {
                        break;
                    }
                }
            } else if (op == IR_PHI) {
                // A phi whose operands are one value, equal constants, or itself.
                u32 operands = ir->c[v];
                u32 same = IR_NO_VALUE;
                bool trivial = true;
                for (u32 i = 0; i < ir->extra.items[operands] && trivial; i++) {
                    u32 x = operand(ir, ir->extra.items[operands + 1 + i]);
                    if (x == v || x == same) continue;
                    if (same != IR_NO_VALUE) {
                        bool same_const = is_constant(ir, x) && is_constant(ir, same) &&
                                          ir->types[x] == ir->types[same] && ir->constants[x] == ir->constants[same];
                        if (same_const) continue;
                        trivial = false;
                    }
                    same = x;
                }
                if (trivial && same != IR_NO_VALUE) {
                    if (is_constant(ir, same)) {
                        // A constant folded inside one incoming block does not dominate
                        // the join and can be cleared when that block becomes unreachable.
                        // Emit a blockless constant so the phi becomes IR_NOP and stays valid.
                        u32 fresh = ir_constant_new(ir, (Ir_Type)ir->types[v], ir_canonical((Ir_Type)ir->types[v], ir->constants[same]));
                        replace(ir, v, fresh);
                    } else {
                        replace(ir, v, same);
                    }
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

static u32 value_append(Ir *ir, Ir_Op op, Ir_Type type, u32 block) {
    return ir_value_new(ir, op, type, block);
}

// An instruction that can run on a path where the source did not run it:
// no effect, no trap, no read of memory.
static bool speculable(Ir_Op op) {
    return (op >= IR_ADD && op <= IR_GREATER_EQUAL && op != IR_DIVIDE && op != IR_REMAINDER) || op == IR_NEGATE || op == IR_NOT ||
           op == IR_CONVERT || op == IR_BITCAST || op == IR_SELECT || op == IR_MULTIPLY_HIGH || op == IR_FLOAT_MIN || op == IR_FLOAT_MAX ||
           op == IR_BYTE_SWAP || op == IR_CLZ || op == IR_CTZ || op == IR_CONSTANT || op == IR_DATA || op == IR_PROCEDURE;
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

// The block of each use of a value, or false when its uses are in more
// than one block or outside the allowed one: one scan of the procedure.
static bool uses_in_one_block(Ir *ir, u32 value, u32 *block_out, u32 except) {
    bool result = true;
    *block_out = IR_NO_VALUE;
    for (u32 b = 0; b < ir->block_count && result; b++) {
        U32_Array *list = &ir->block_instructions[b];
        for (u32 k = 0; k < list->count && result; k++) {
            u32 w = list->items[k];
            if (w == except) continue;
            IR_FOR_EACH_OPERAND(ir, w, x, {
                if (x == value) {
                    if (*block_out == IR_NO_VALUE) *block_out = b;
                    else if (*block_out != b) result = false;
                }
            });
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
            fits = side->count > 0 && ir->ops[side->items[0]] != IR_PHI;
        }
        U32_Array *predecessors = &ir->block_predecessors[block];
        u32 operands = ir->c[condition];
        for (u32 i = 0; i < predecessors->count && fits; i++) {
            u32 from = predecessors->items[i];
            u32 jump = terminator(ir, from);
            fits = from != block && from != sides[0] && from != sides[1] && is_constant(ir, operand(ir, ir->extra.items[operands + 1 + i])) &&
                   jump != IR_NO_VALUE && (ir->ops[jump] == IR_JUMP || (ir->ops[jump] == IR_BRANCH && ir->b[jump] != ir->c[jump] &&
                   ir->b[jump] != sides[0] && ir->b[jump] != sides[1] && ir->c[jump] != sides[0] && ir->c[jump] != sides[1]));
            if (fits) {
                u32 target = ir->constants[operand(ir, ir->extra.items[operands + 1 + i])] != 0 ? sides[0] : sides[1];
                U32_Array *side_preds = &ir->block_predecessors[target];
                for (u32 p = 0; p < side_preds->count && fits; p++) {
                    if (side_preds->items[p] == from) fits = false;
                }
            }
        }
        u32 where = IR_NO_VALUE;
        if (fits) fits = uses_in_one_block(ir, condition, &where, last) && where == IR_NO_VALUE;
        // Each other phi is read in one side only, and that side must have block
        // as its only predecessor so the moved phi matches its predecessor list.
        u32 targets[64];
        for (u32 k = 0; k < phi_count && fits; k++) {
            u32 phi = list->items[k];
            targets[k] = IR_NO_VALUE;
            if (phi == condition) continue;
            fits = uses_in_one_block(ir, phi, &where, IR_NO_VALUE) &&
                   (where == IR_NO_VALUE || ((where == sides[0] || where == sides[1]) && ir->block_predecessors[where].count == 1));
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
        for (u32 s = 0; s < 2; s++) {
            U32_Array *sp = &ir->block_predecessors[sides[s]];
            u32 kept = 0;
            for (u32 p = 0; p < sp->count; p++) {
                if (sp->items[p] != block) sp->items[kept++] = sp->items[p];
            }
            sp->count = kept;
        }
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
            u32 moved = ir_value_new(ir, IR_PHI, (Ir_Type)ir->types[phi], side);
            u32 phi_list = ir_list_add(ir, side_count);
            ir->c[moved] = phi_list;
            u32 at = 0;
            for (u32 i = 0; i < count; i++) {
                if (chosen[i] != side) continue;
                ir->extra.items[phi_list + 1 + at] = operand(ir, ir->extra.items[ir->c[phi] + 1 + i]);
                at++;
            }
            ir_insert_before(ir, side, 0, moved);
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
        // A branch into a shared multi-predecessor merge (such as a switch
        // latch, either directly or through a phi-only jump block) whose
        // condition depends on a memory load stays a branch: a cmov serializes
        // the load onto the loop-carried value and hides branch history from
        // any indirect dispatch.
        bool shared_merge = ir->block_predecessors[join].count > 2;
        u32 merge = join;
        for (u32 hop = 0; hop < 4 && !shared_merge; hop++) {
            U32_Array *ml = &ir->block_instructions[merge];
            if (ml->count == 0) break;
            u32 mt = ml->items[ml->count - 1];
            if (ir->ops[mt] != IR_JUMP) break;
            bool phi_only = true;
            for (u32 k = 0; k + 1 < ml->count && phi_only; k++) {
                if (ir->ops[ml->items[k]] != IR_PHI) phi_only = false;
            }
            if (!phi_only) break;
            merge = ir->a[mt];
            if (ir->block_predecessors[merge].count > 2) shared_merge = true;
        }
        if (shared_merge && condition < ir->count) {
            bool from_load = ir->ops[condition] == IR_LOAD;
            if (!from_load && ir->ops[condition] >= IR_EQUAL && ir->ops[condition] <= IR_GREATER_EQUAL) {
                u32 ca = operand(ir, ir->a[condition]);
                u32 cb = operand(ir, ir->b[condition]);
                from_load = (ca < ir->count && ir->ops[ca] == IR_LOAD) || (cb < ir->count && ir->ops[cb] == IR_LOAD);
            }
            if (from_load) continue;
        }
        // The block that enters the join on each side.
        u32 from[2] = {arms[0] ? sides[0] : block, arms[1] ? sides[1] : block};
        u32 index[2] = {predecessor_index(ir, join, from[0]), predecessor_index(ir, join, from[1])};
        U32_Array *phis = &ir->block_instructions[join];
        bool valid_edges = index[0] < ir->block_predecessors[join].count && index[1] < ir->block_predecessors[join].count;
        bool integers = valid_edges;
        u32 join_phis = 0;
        for (u32 k = 0; k < phis->count && integers && ir->ops[phis->items[k]] == IR_PHI; k++) {
            if (is_float((Ir_Type)ir->types[phis->items[k]])) integers = false;
            join_phis++;
        }
        // Match exact IEEE-754 float min/max: (a < b ? a : b) -> minsd/minss,
        // (a > b ? a : b) -> maxsd/maxss (bit-identical for NaN and signed zero).
        bool float_minmax = false;
        Ir_Op minmax_op = IR_NOP;
        if (!integers && valid_edges && phis->count >= 1 && ir->ops[phis->items[0]] == IR_PHI &&
            (phis->count == 1 || ir->ops[phis->items[1]] != IR_PHI) &&
            is_float((Ir_Type)ir->types[phis->items[0]]) &&
            (ir->ops[condition] == IR_LESS || ir->ops[condition] == IR_GREATER)) {
            u32 phi = phis->items[0];
            u32 operands = ir->c[phi];
            u32 true_val = operand(ir, ir->extra.items[operands + 1 + index[0]]);
            u32 false_val = operand(ir, ir->extra.items[operands + 1 + index[1]]);
            u32 cond_a = operand(ir, ir->a[condition]);
            u32 cond_b = operand(ir, ir->b[condition]);
            bool same_a = true_val == cond_a || (is_constant(ir, true_val) && is_constant(ir, cond_a) && ir->types[true_val] == ir->types[cond_a] && ir->constants[true_val] == ir->constants[cond_a]);
            bool same_b = false_val == cond_b || (is_constant(ir, false_val) && is_constant(ir, cond_b) && ir->types[false_val] == ir->types[cond_b] && ir->constants[false_val] == ir->constants[cond_b]);
            if (same_a && same_b && ir->types[true_val] == ir->types[phi] && ir->types[false_val] == ir->types[phi]) {
                float_minmax = true;
                minmax_op = ir->ops[condition] == IR_LESS ? IR_FLOAT_MIN : IR_FLOAT_MAX;
                join_phis = 1;
            }
        }
        // Each phi costs a select and keeps both of its values live: past
        // two, the branch costs less unless it mispredicts. The state of a
        // tokenizer (in a word or not) changes three values on a branch that
        // the processor predicts well.
        if ((!integers && !float_minmax) || join_phis > 2) continue;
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
            u32 true_val = operand(ir, ir->extra.items[operands + 1 + index[0]]);
            u32 false_val = operand(ir, ir->extra.items[operands + 1 + index[1]]);
            u32 select = ir_value_new(ir, float_minmax ? minmax_op : IR_SELECT, (Ir_Type)ir->types[phi], block);
            if (float_minmax) {
                ir->a[select] = true_val;
                ir->b[select] = false_val;
                ir->c[select] = IR_NO_VALUE;
            } else {
                ir->a[select] = condition;
                ir->b[select] = true_val;
                ir->c[select] = false_val;
            }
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

// The values that nothing uses go, from the instructions with an effect back.
static void dead_remove(Ir *ir, Arena *scratch) {
    u8 *live = ARENA_PUSH_ARRAY(scratch, u8, ir->count + 1);
    u32 *work = ARENA_PUSH_ARRAY(scratch, u32, ir->count + 1);
    u32 work_count = 0;
    for (u32 block = 0; block < ir->block_count; block++) {
        U32_Array *list = &ir->block_instructions[block];
        for (u32 k = 0; k < list->count; k++) {
            u32 v = list->items[k];
            if (ir_has_effect(ir, v) && !live[v]) {
                live[v] = 1;
                work[work_count++] = v;
            }
        }
    }
    while (work_count > 0) {
        u32 v = work[--work_count];
        IR_FOR_EACH_OPERAND(ir, v, x, {
            if (x < ir->count && !live[x]) {
                live[x] = 1;
                work[work_count++] = x;
            }
        });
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

static Ir_Type carrier_type_of(u64 size) {
    return size == 1 ? IR_U8 : size == 2 ? IR_U16 : size == 4 ? IR_U32 : IR_64;
}

// The fields of a slot that can become values, or false when an address
// of it escapes or two accesses overlap incompatibly. Same-width overlapping
// types (e.g. union payloads i64/f64) share an integer carrier via IR_BITCAST;
// sub-word integer loads contained in a wider stored field extract from it.
static bool promotable(Ir *ir, u32 slot, Promotion *p) {
    bool result = true;
    p->field_count = 0;
    // Pass 1: check escapes and collect field shapes from stores.
    for (u32 block = 0; block < ir->block_count && result; block++) {
        U32_Array *list = &ir->block_instructions[block];
        for (u32 k = 0; k < list->count && result; k++) {
            u32 v = list->items[k];
            Ir_Op op = (Ir_Op)ir->ops[v];
            u64 offset;
            bool address_of_slot = op == IR_ADD && operand(ir, ir->a[v]) == slot && is_constant(ir, operand(ir, ir->b[v]));
            if (address_of_slot) continue;
            bool plain_load = (op == IR_LOAD && !(ir->b2[v] & LOAD_VOLATILE)) || op == IR_VECTOR_LOAD;
            if (plain_load && slot_offset(ir, slot, ir->a[v], &offset)) continue;
            bool plain_store = (op == IR_STORE && !(ir->b2[v] & STORE_VOLATILE)) || op == IR_VECTOR_STORE;
            if (plain_store && slot_offset(ir, slot, ir->a[v], &offset)) {
                u32 stored = operand(ir, ir->b[v]);
                u64 ignored;
                if (stored == slot || slot_offset(ir, slot, stored, &ignored)) {
                    result = false;
                } else {
                    Ir_Type type = (Ir_Type)ir->types[stored];
                    u64 size = ir_size(type);
                    u32 found = FIELDS_MOST;
                    for (u32 f = 0; f < p->field_count && result; f++) {
                        u64 foff = p->offsets[f];
                        u64 fsize = ir_size((Ir_Type)p->types[f]);
                        bool overlap = offset < foff + fsize && foff < offset + size;
                        if (foff == offset && fsize == size) {
                            found = f;
                            if (p->types[f] != type) {
                                if (size <= 8) p->types[f] = (u8)carrier_type_of(size);
                                else result = false;
                            }
                        } else if (overlap) {
                            result = false;
                        }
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
                }
                continue;
            }
            if (op == IR_ZERO && operand(ir, ir->a[v]) == slot && ir->c[v] == ir->a[slot]) continue;
            // Any other use of the slot or of an address in it: it escapes.
            IR_FOR_EACH_OPERAND(ir, v, x, {
                u64 ignored;
                if (slot_offset(ir, slot, x, &ignored)) result = false;
            });
        }
    }
    // Pass 2: match loads against stored fields (allowing same-width bitcasts
    // and sub-word integer extractions) or add read-only fields.
    for (u32 block = 0; block < ir->block_count && result; block++) {
        U32_Array *list = &ir->block_instructions[block];
        for (u32 k = 0; k < list->count && result; k++) {
            u32 v = list->items[k];
            Ir_Op op = (Ir_Op)ir->ops[v];
            u64 offset;
            bool plain_load = (op == IR_LOAD && !(ir->b2[v] & LOAD_VOLATILE)) || op == IR_VECTOR_LOAD;
            if (!plain_load || !slot_offset(ir, slot, ir->a[v], &offset)) continue;
            Ir_Type type = (Ir_Type)ir->types[v];
            u64 size = ir_size(type);
            u32 found = FIELDS_MOST;
            for (u32 f = 0; f < p->field_count && result; f++) {
                u64 foff = p->offsets[f];
                u64 fsize = ir_size((Ir_Type)p->types[f]);
                bool overlap = offset < foff + fsize && foff < offset + size;
                if (foff == offset && fsize == size) {
                    if (p->types[f] == type || size <= 8) found = f;
                    else result = false;
                } else if (offset >= foff && offset + size <= foff + fsize && size < fsize && fsize <= 8 && !is_float(type)) {
                    // Sub-word integer read: keep carrier unsigned integer so logical shifts zero-fill.
                    found = f;
                    Ir_Type carrier = carrier_type_of(fsize);
                    if (p->types[f] != carrier) p->types[f] = (u8)carrier;
                } else if (overlap) {
                    result = false;
                }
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

static u32 field_containing(Promotion *p, u64 offset, u64 size) {
    u32 result = FIELDS_MOST;
    for (u32 f = 0; f < p->field_count; f++) {
        u64 foff = p->offsets[f];
        u64 fsize = ir_size((Ir_Type)p->types[f]);
        if (offset >= foff && offset + size <= foff + fsize) result = f;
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
            for (u32 k = 0; k < ir->block_instructions[block].count; k++) {
                u32 v = ir->block_instructions[block].items[k];
                Ir_Op op = (Ir_Op)ir->ops[v];
                u64 offset;
                if ((op == IR_STORE || op == IR_VECTOR_STORE) && slot_offset(ir, slot, ir->a[v], &offset)) {
                    u32 value = operand(ir, ir->b[v]);
                    Ir_Type vtype = (Ir_Type)ir->types[value];
                    u32 f = field_containing(&p, offset, ir_size(vtype));
                    Ir_Type ftype = (Ir_Type)p.types[f];
                    if (vtype != ftype) {
                        Ir_Op coerce_op = (is_float(vtype) || is_float(ftype)) ? IR_BITCAST : IR_CONVERT;
                        u32 coerced = value_append(ir, coerce_op, ftype, block);
                        ir->a[coerced] = value;
                        ir_insert_before(ir, block, k, coerced);
                        ir->b[v] = coerced;
                        value = coerced;
                        k++;
                    }
                    p.end[f * ir->block_count + block] = value + 1;
                } else if (op == IR_ZERO && operand(ir, ir->a[v]) == slot) {
                    for (u32 f = 0; f < p.field_count; f++) {
                        u32 zero = ir_constant_new(ir, (Ir_Type)p.types[f], 0);
                        p.end[f * ir->block_count + block] = zero + 1;
                    }
                }
            }
        }
        // Each load reads the value of its field at its place.
        u32 *current = ARENA_PUSH_ARRAY(scratch, u32, p.field_count + 1);
        for (u32 block = 0; block < ir->block_count; block++) {
            for (u32 f = 0; f < p.field_count; f++) current[f] = IR_NO_VALUE;
            for (u32 k = 0; k < ir->block_instructions[block].count; k++) {
                u32 v = ir->block_instructions[block].items[k];
                Ir_Op op = (Ir_Op)ir->ops[v];
                u64 offset;
                if ((op == IR_STORE || op == IR_VECTOR_STORE) && slot_offset(ir, slot, ir->a[v], &offset)) {
                    u32 value = operand(ir, ir->b[v]);
                    u32 f = field_containing(&p, offset, ir_size((Ir_Type)ir->types[value]));
                    current[f] = value;
                    ir->ops[v] = IR_NOP;
                } else if (op == IR_ZERO && operand(ir, ir->a[v]) == slot) {
                    for (u32 f = 0; f < p.field_count; f++) current[f] = ir_constant_new(ir, (Ir_Type)p.types[f], 0);
                    ir->ops[v] = IR_NOP;
                } else if ((op == IR_LOAD || op == IR_VECTOR_LOAD) && slot_offset(ir, slot, ir->a[v], &offset)) {
                    Ir_Type ltype = (Ir_Type)ir->types[v];
                    u32 f = field_containing(&p, offset, ir_size(ltype));
                    u32 value = current[f] != IR_NO_VALUE ? current[f] : promotion_entry(&p, f, block);
                    // The list may have grown with phis: resync k to v.
                    U32_Array *list = &ir->block_instructions[block];
                    while (k < list->count && list->items[k] != v) k++;
                    Ir_Type ftype = (Ir_Type)p.types[f];
                    u64 foff = p.offsets[f];
                    if (offset == foff && ltype == ftype) {
                        replace(ir, v, value);
                    } else if (offset == foff && ir_size(ltype) == ir_size(ftype)) {
                        ir->ops[v] = (is_float(ltype) || is_float(ftype)) ? IR_BITCAST : IR_CONVERT;
                        ir->a[v] = value;
                        ir->b[v] = IR_NO_VALUE;
                        ir->c[v] = IR_NO_VALUE;
                        ir->b2[v] = 0;
                        ir->constants[v] = 0;
                    } else {
                        u32 src = value;
                        if (offset > foff) {
                            u32 shift_amt = ir_constant_new(ir, ftype, (i64)((offset - foff) * 8));
                            u32 shifted = value_append(ir, IR_SHIFT_RIGHT, ftype, block);
                            ir->a[shifted] = value;
                            ir->b[shifted] = shift_amt;
                            ir->c[shifted] = (u32)(ir_size(ftype) * 8);
                            ir->b2[shifted] = 0;
                            ir_insert_before(ir, block, k, shifted);
                            k++;
                            src = shifted;
                        }
                        ir->ops[v] = IR_CONVERT;
                        ir->a[v] = src;
                        ir->b[v] = IR_NO_VALUE;
                        ir->c[v] = IR_NO_VALUE;
                        ir->b2[v] = 0;
                        ir->constants[v] = 0;
                    }
                }
            }
        }
        ir->replacements[slot] = IR_NO_VALUE;
    }
    return result;
}

// A copy from a slot that only its block wrote before it, and that nothing
// else reads: the copy becomes the same writes to its target. A compound
// literal copied into a variable is the common case.
static void copy_forward(Ir *ir, Arena *scratch) {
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
                    IR_FOR_EACH_OPERAND(ir, v, x, {
                        if (slot_offset(ir, source, x, &offset)) alone = false;
                    });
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

// Offset of address from an arbitrary SSA pointer ptr: ptr or ptr + constant.
static bool ptr_offset(Ir *ir, u32 ptr, u32 address, u64 *offset) {
    bool result = false;
    address = operand(ir, address);
    if (address == ptr) {
        *offset = 0;
        result = true;
    } else if (address != IR_NO_VALUE && ir->ops[address] == IR_ADD) {
        u32 x = operand(ir, ir->a[address]);
        u32 y = operand(ir, ir->b[address]);
        if (x == ptr && is_constant(ir, y)) {
            *offset = (u64)ir->constants[y];
            result = true;
        } else if (y == ptr && is_constant(ir, x)) {
            *offset = (u64)ir->constants[x];
            result = true;
        }
    }
    return result;
}

// Fold IR_ZERO(ptr, 8 or 16) followed by word-aligned stores into 64-bit
// stores (widening unsigned sub-word values to 64-bit zero-extended stores),
// eliminating redundant zeroing and enabling address folding and store forwarding.
static void zeros_fold(Ir *ir) {
    for (u32 block = 0; block < ir->block_count; block++) {
        for (u32 k = 0; k < ir->block_instructions[block].count; k++) {
            u32 v = ir->block_instructions[block].items[k];
            if (ir->ops[v] != IR_ZERO || (ir->c[v] != 8 && ir->c[v] != 16)) continue;
            u32 ptr = operand(ir, ir->a[v]);
            if (ptr == IR_NO_VALUE || ir->ops[ptr] == IR_SLOT) continue;
            u32 words = ir->c[v] / 8;
            u32 word_store[2] = {IR_NO_VALUE, IR_NO_VALUE};
            bool ok = true;
            U32_Array *list = &ir->block_instructions[block];
            for (u32 j = k + 1; j < list->count && ok; j++) {
                u32 w = list->items[j];
                Ir_Op wop = (Ir_Op)ir->ops[w];
                if (wop == IR_STORE && !(ir->b2[w] & STORE_VOLATILE)) {
                    u64 off = 0;
                    if (!ptr_offset(ir, ptr, ir->a[w], &off)) break;
                    if (off != 0 && !(words == 2 && off == 8)) {
                        ok = false;
                        break;
                    }
                    u32 idx = (u32)(off / 8);
                    u32 val = operand(ir, ir->b[w]);
                    Ir_Type vt = (Ir_Type)ir->types[val];
                    bool widenable = vt == IR_64 || vt == IR_F64 || vt == IR_U8 || vt == IR_U16 || vt == IR_U32;
                    if (!widenable || word_store[idx] != IR_NO_VALUE) {
                        ok = false;
                        break;
                    }
                    word_store[idx] = w;
                } else if (wop == IR_LOAD || wop == IR_VECTOR_LOAD || ir_has_effect(ir, w)) {
                    break;
                }
            }
            if (!ok || (word_store[0] == IR_NO_VALUE && word_store[1] == IR_NO_VALUE)) continue;
            for (u32 idx = 0; idx < words; idx++) {
                if (word_store[idx] != IR_NO_VALUE) {
                    u32 w = word_store[idx];
                    u32 val = operand(ir, ir->b[w]);
                    Ir_Type vt = (Ir_Type)ir->types[val];
                    if (vt != IR_64 && vt != IR_F64) {
                        if (is_constant(ir, val)) {
                            u32 wide = ir_constant_new(ir, IR_64, ir_canonical(vt, ir->constants[val]));
                            ir->b[w] = wide;
                        } else {
                            u32 wide = value_append(ir, IR_CONVERT, IR_64, block);
                            ir->a[wide] = val;
                            U32_Array *bl = &ir->block_instructions[block];
                            u32 pos = k + 1;
                            while (pos < bl->count && bl->items[pos] != w) pos++;
                            ir_insert_before(ir, block, pos, wide);
                            ir->b[w] = wide;
                        }
                    }
                } else {
                    u32 zero_val = ir_constant_new(ir, IR_64, 0);
                    u32 at = ptr;
                    if (idx == 1) {
                        u32 eight = ir_constant_new(ir, IR_64, 8);
                        at = value_append(ir, IR_ADD, IR_64, block);
                        ir->a[at] = ptr;
                        ir->b[at] = eight;
                        ir_insert_before(ir, block, k, at);
                        k++;
                    }
                    u32 st = value_append(ir, IR_STORE, IR_VOID, block);
                    ir->a[st] = at;
                    ir->b[st] = zero_val;
                    ir_insert_before(ir, block, k, st);
                    k++;
                }
            }
            ir->ops[v] = IR_NOP;
            ir->replacements[v] = IR_NO_VALUE;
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
    u8 *stores;       // 1 if store, 0 if load
    u32 count;
} Slot_Shapes;

static u32 slot_base(Ir *ir, u32 address, u64 *offset);

static void slot_shapes_find(Ir *ir, Arena *arena, Slot_Shapes *s) {
    s->first = ARENA_PUSH_ARRAY(arena, u32, ir->count + 1);
    s->next = ARENA_PUSH_ARRAY(arena, u32, ir->count + 1);
    s->offsets = ARENA_PUSH_ARRAY(arena, u64, ir->count + 1);
    s->types = ARENA_PUSH_ARRAY(arena, u8, ir->count + 1);
    s->stores = ARENA_PUSH_ARRAY(arena, u8, ir->count + 1);
    s->count = 0;
    for (u32 block = 0; block < ir->block_count; block++) {
        U32_Array *list = &ir->block_instructions[block];
        for (u32 k = 0; k < list->count; k++) {
            u32 v = list->items[k];
            Ir_Op op = (Ir_Op)ir->ops[v];
            u64 offset;
            bool is_access = op == IR_LOAD || op == IR_STORE || op == IR_VECTOR_LOAD || op == IR_VECTOR_STORE;
            u32 slot = is_access ? slot_base(ir, ir->a[v], &offset) : IR_NO_VALUE;
            if (slot == IR_NO_VALUE) continue;
            Ir_Type type = (op == IR_VECTOR_LOAD || op == IR_VECTOR_STORE) ? IR_V128 :
                           op == IR_LOAD ? (Ir_Type)ir->types[v] : (Ir_Type)ir->types[operand(ir, ir->b[v])];
            u32 i = s->count++;
            s->offsets[i] = offset;
            s->types[i] = (u8)type;
            s->stores[i] = (op == IR_STORE || op == IR_VECTOR_STORE) ? 1 : 0;
            s->next[i] = s->first[slot];
            s->first[slot] = i + 1;
        }
    }
}

// Widest aligned access of the slot starting at offset that fits in size bytes
// (preferring integer over float on equal size so union payloads copy in GPRs).
static Ir_Type copy_piece_type(Slot_Shapes *s, u32 slot, u64 offset, u64 size) {
    Ir_Type result = IR_VOID;
    u64 best_size = 0;
    for (u32 i = s->first[slot]; i != 0; i = s->next[i - 1]) {
        Ir_Type type = (Ir_Type)s->types[i - 1];
        u64 tsize = ir_size(type);
        if (s->offsets[i - 1] == offset && tsize <= size && offset % tsize == 0) {
            if (tsize > best_size || (tsize == best_size && is_float(result) && !is_float(type))) {
                result = type;
                best_size = tsize;
            }
        }
    }
    return result;
}

// Whether slot has any access strictly inside (offset, offset + span) or a
// narrower store at offset that would conflict with widening offset to span.
static bool slot_blocks_widen(Slot_Shapes *s, u32 slot, u64 offset, u64 span) {
    bool blocked = false;
    for (u32 i = s->first[slot]; i != 0 && !blocked; i = s->next[i - 1]) {
        u64 aoff = s->offsets[i - 1];
        u64 asize = ir_size((Ir_Type)s->types[i - 1]);
        if ((aoff > offset && aoff < offset + span) || (aoff < offset && aoff + asize > offset)) blocked = true;
        if (aoff == offset && s->stores[i - 1] && asize < span) blocked = true;
    }
    return blocked;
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
                if (type != IR_VOID && ir_size(type) < 8 && size - at >= 8 && at % 8 == 0 &&
                    (source_slot == IR_NO_VALUE || (source_offset + at) % 8 == 0) &&
                    (target_slot == IR_NO_VALUE || (target_offset + at) % 8 == 0)) {
                    bool blocked = (source_slot < shaped && slot_blocks_widen(&shapes, source_slot, source_offset + at, 8)) ||
                                   (target_slot < shaped && slot_blocks_widen(&shapes, target_slot, target_offset + at, 8));
                    if (!blocked) type = IR_64;
                }
                if (type == IR_VOID) {
                    u64 left = size - at;
                    bool aligned16 = (source_slot != IR_NO_VALUE && ir->b[source_slot] >= 16) || (target_slot != IR_NO_VALUE && ir->b[target_slot] >= 16);
                    type = left >= 16 && at % 16 == 0 && aligned16 ? IR_V128 :
                           left >= 8 && at % 8 == 0 ? IR_64 : left >= 4 && at % 4 == 0 ? IR_U32 : left >= 2 && at % 2 == 0 ? IR_U16 : IR_U8;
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
                loaded[i] = value_append(ir, types[i] == IR_V128 ? IR_VECTOR_LOAD : IR_LOAD, types[i], block);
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
                u32 store = value_append(ir, types[i] == IR_V128 ? IR_VECTOR_STORE : IR_STORE, IR_VOID, block);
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
    zeros_fold(ir);
    copies_split(ir, scratch);
    u32 count = ir->count;
    for (u32 v = 0; v < count; v++) {
        if (ir->ops[v] == IR_SLOT) promote(ir, v, scratch);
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
        ir_nops_remove(ir);
    }
    vectors_promote(ir);
    scalar_replace(ir, scratch.arena);
    bool changed = true;
    for (u32 round = 0; round < ROUNDS_MOST && changed; round++) {
        changed = fold(ir);
        if (unreachable_remove(ir, scratch.arena)) changed = true;
        ir_nops_remove(ir);
        if (branches_thread(ir)) changed = true;
        ir_nops_remove(ir);
        // If-conversion waits for a round where nothing else changes (or the
        // last two rounds): the threading of a branch on a phi of constants
        // must see the branch first.
        bool convert_now = convert && (!changed || round + 2 >= ROUNDS_MOST);
        if (convert_now && branches_convert(ir)) changed = true;
        if (blocks_merge(ir)) changed = true;
        ir_nops_remove(ir);
    }
    if (unreachable_remove(ir, scratch.arena)) ir_nops_remove(ir);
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

void optimize_fold(Ir *ir) {
    Temp scratch = scratch_begin(&ir->arena, 1);
    bool changed = true;
    for (u32 round = 0; round < 4 && changed; round++) {
        changed = fold(ir);
        if (unreachable_remove(ir, scratch.arena)) changed = true;
        ir_nops_remove(ir);
        if (blocks_merge(ir)) changed = true;
        ir_nops_remove(ir);
    }
    dead_remove(ir, scratch.arena);
    ir_resolve_operands(ir);
    scratch_end(scratch);
}

static bool tail_accumulator_op(Ir_Op op) {
    return op == IR_ADD || op == IR_MULTIPLY || op == IR_OR || op == IR_XOR;
}

static i64 tail_accumulator_identity(Ir_Op op) {
    return op == IR_MULTIPLY ? 1 : 0;
}

// Whether block rb is a merged single-value return block `[phi, return phi]`.
static bool is_merged_return(Ir *ir, u32 rb, u32 *phi_out) {
    bool result = false;
    if (rb != 0 && rb < ir->block_count) {
        U32_Array *list = &ir->block_instructions[rb];
        if (list->count == 2 && ir->ops[list->items[0]] == IR_PHI && ir->ops[list->items[1]] == IR_RETURN) {
            u32 phi = list->items[0];
            u32 rlist = ir->c[list->items[1]];
            if (rlist != IR_NO_VALUE && ir->extra.items[rlist] == 1 && operand(ir, ir->extra.items[rlist + 1]) == phi) {
                *phi_out = phi;
                result = true;
            }
        }
    }
    return result;
}

// Match a tail call in block b (either ending in `return` or jumping to a
// merged return block). Supports direct tail calls and 1- or 2-op associative
// accumulator chains (e.g. `return 1 + f(left) + f(right)`).
static bool tail_match_block(Ir *ir, u32 b, u32 procedure, u32 param_count, bool void_return, Ir_Type ret_type,
                             const u32 *uses, Ir_Op *acc_op, Ir_Type *acc_type,
                             u32 *call_out, u32 *comb1_out, u32 *comb2_out, u32 *other1_out, u32 *merged_out) {
    bool result = false;
    *call_out = IR_NO_VALUE;
    *comb1_out = IR_NO_VALUE;
    *comb2_out = IR_NO_VALUE;
    *other1_out = IR_NO_VALUE;
    *merged_out = IR_NO_VALUE;
    U32_Array *list = &ir->block_instructions[b];
    if (list->count >= 2) {
        u32 term = list->items[list->count - 1];
        u32 rval = IR_NO_VALUE;
        bool has_ret = false;
        if (ir->ops[term] == IR_RETURN) {
            u32 rlist = ir->c[term];
            u32 rcount = rlist == IR_NO_VALUE ? 0 : ir->extra.items[rlist];
            if (rcount <= 1) {
                rval = rcount == 1 ? operand(ir, ir->extra.items[rlist + 1]) : IR_NO_VALUE;
                has_ret = true;
            }
        } else if (ir->ops[term] == IR_JUMP && !void_return) {
            u32 rb = ir->a[term];
            u32 phi = IR_NO_VALUE;
            if (is_merged_return(ir, rb, &phi)) {
                u32 idx = predecessor_index(ir, rb, b);
                if (idx < ir->block_predecessors[rb].count) {
                    rval = operand(ir, ir->extra.items[ir->c[phi] + 1 + idx]);
                    *merged_out = rb;
                    has_ret = true;
                }
            }
        }
        if (has_ret) {
            u32 prev = list->items[list->count - 2];
            if (ir->ops[prev] == IR_CALL && ir->a[prev] == procedure && ir->b[prev] == IR_NO_VALUE &&
                ir->c[prev] != IR_NO_VALUE && ir->extra.items[ir->c[prev]] == param_count &&
                (void_return || (rval == prev && uses[prev] == 1))) {
                *call_out = prev;
                result = true;
            } else if (!void_return && list->count >= 3) {
                // 1-op chain: call; comb1 = op(other1, call); ret/jmp comb1
                u32 c1 = list->items[list->count - 2];
                u32 k = list->items[list->count - 3];
                Ir_Op cop = (Ir_Op)ir->ops[c1];
                Ir_Type ctype = (Ir_Type)ir->types[c1];
                if (rval == c1 && uses[c1] == 1 && tail_accumulator_op(cop) && !is_float(ctype) && ctype != IR_V128 &&
                    ctype == ret_type && ir->ops[k] == IR_CALL && ir->a[k] == procedure && ir->b[k] == IR_NO_VALUE &&
                    ir->c[k] != IR_NO_VALUE && ir->extra.items[ir->c[k]] == param_count &&
                    (Ir_Type)ir->types[k] == ctype && uses[k] == 1) {
                    u32 ca = operand(ir, ir->a[c1]);
                    u32 cb = operand(ir, ir->b[c1]);
                    if ((ca == k) != (cb == k)) {
                        u32 other = ca == k ? cb : ca;
                        if ((Ir_Type)ir->types[other] == ctype && (*acc_op == IR_NOP || (*acc_op == cop && *acc_type == ctype))) {
                            *acc_op = cop;
                            *acc_type = ctype;
                            *call_out = k;
                            *comb1_out = c1;
                            *other1_out = other;
                            result = true;
                        }
                    }
                }
            }
            if (!result && !void_return && list->count >= 4) {
                // 2-op chain: call; c1 = op(other1, call); c2 = op(other2, c1); ret/jmp c2
                u32 c2 = list->items[list->count - 2];
                u32 c1 = list->items[list->count - 3];
                u32 k = list->items[list->count - 4];
                Ir_Op cop = (Ir_Op)ir->ops[c2];
                Ir_Type ctype = (Ir_Type)ir->types[c2];
                if (rval == c2 && uses[c2] == 1 && uses[c1] == 1 && (Ir_Op)ir->ops[c1] == cop && (Ir_Type)ir->types[c1] == ctype &&
                    tail_accumulator_op(cop) && !is_float(ctype) && ctype != IR_V128 && ctype == ret_type &&
                    ir->ops[k] == IR_CALL && ir->a[k] == procedure && ir->b[k] == IR_NO_VALUE &&
                    ir->c[k] != IR_NO_VALUE && ir->extra.items[ir->c[k]] == param_count &&
                    (Ir_Type)ir->types[k] == ctype && uses[k] == 1) {
                    u32 c1a = operand(ir, ir->a[c1]);
                    u32 c1b = operand(ir, ir->b[c1]);
                    u32 c2a = operand(ir, ir->a[c2]);
                    u32 c2b = operand(ir, ir->b[c2]);
                    if ((c1a == k) != (c1b == k) && (c2a == c1) != (c2b == c1)) {
                        u32 other1 = c1a == k ? c1b : c1a;
                        u32 other2 = c2a == c1 ? c2b : c2a;
                        if ((Ir_Type)ir->types[other1] == ctype && (Ir_Type)ir->types[other2] == ctype &&
                            (*acc_op == IR_NOP || (*acc_op == cop && *acc_type == ctype))) {
                            *acc_op = cop;
                            *acc_type = ctype;
                            *call_out = k;
                            *comb1_out = c1;
                            *comb2_out = c2;
                            *other1_out = other1;
                            result = true;
                        }
                    }
                }
            }
        }
    }
    return result;
}

// Direct and associative-accumulator self-tail-recursion elimination:
// turns `return self(args...)` and `return x op self(args...)` (for integer
// associative-commutative ops +, *, |, ^) into a loop back to the entry.
bool tail_calls_eliminate(Ir *ir, u32 procedure) {
    bool result = false;
    bool eligible = ir->block_count > 0 && ir->block_predecessors[0].count == 0;
    u32 param_count = 0;
    u32 param_values[16];
    if (eligible) {
        U32_Array *entry = &ir->block_instructions[0];
        while (param_count < entry->count && ir->ops[entry->items[param_count]] == IR_PARAMETER) {
            u32 p = entry->items[param_count];
            u32 idx = ir->a[p];
            if (idx >= 16 || param_count >= 16) eligible = false;
            else param_values[idx] = p;
            param_count++;
        }
        if (param_count == entry->count) eligible = false;
        for (u32 i = 0; i < param_count && eligible; i++) {
            bool found = false;
            for (u32 k = 0; k < param_count && !found; k++) {
                if (ir->a[entry->items[k]] == i) found = true;
            }
            if (!found) eligible = false;
        }
    }
    Temp scratch = scratch_begin(&ir->arena, 1);
    u32 *uses = NULL;
    if (eligible) {
        uses = ARENA_PUSH_ARRAY(scratch.arena, u32, ir->count + 1);
        for (u32 b = 0; b < ir->block_count && eligible; b++) {
            U32_Array *list = &ir->block_instructions[b];
            for (u32 k = 0; k < list->count && eligible; k++) {
                u32 v = list->items[k];
                Ir_Op op = (Ir_Op)ir->ops[v];
                if (op == IR_SLOT || op == IR_SET_CONTEXT) eligible = false;
                if (op == IR_PARAMETER && (b != 0 || k >= param_count)) eligible = false;
                IR_FOR_EACH_OPERAND(ir, v, x, {
                    if (x < ir->count) uses[x]++;
                });
            }
        }
    }
    bool have_ret_type = false;
    Ir_Type ret_type = IR_VOID;
    bool void_return = false;
    if (eligible) {
        for (u32 b = 0; b < ir->block_count && eligible; b++) {
            U32_Array *list = &ir->block_instructions[b];
            if (list->count == 0) continue;
            u32 ret = list->items[list->count - 1];
            if (ir->ops[ret] != IR_RETURN) continue;
            u32 rlist = ir->c[ret];
            u32 rcount = rlist == IR_NO_VALUE ? 0 : ir->extra.items[rlist];
            if (rcount > 1) {
                eligible = false;
                continue;
            }
            u32 rval = rcount == 1 ? operand(ir, ir->extra.items[rlist + 1]) : IR_NO_VALUE;
            if (!have_ret_type) {
                have_ret_type = true;
                void_return = rcount == 0;
                ret_type = rcount == 1 ? (Ir_Type)ir->types[rval] : IR_VOID;
            } else if ((rcount == 0) != void_return || (!void_return && (Ir_Type)ir->types[rval] != ret_type)) {
                eligible = false;
            }
        }
    }
    u32 tail_count = 0;
    Ir_Op acc_op = IR_NOP;
    Ir_Type acc_type = IR_VOID;
    if (eligible && have_ret_type) {
        for (u32 b = 0; b < ir->block_count; b++) {
            u32 call, c1, c2, o1, merged;
            if (tail_match_block(ir, b, procedure, param_count, void_return, ret_type, uses, &acc_op, &acc_type,
                                 &call, &c1, &c2, &o1, &merged)) {
                tail_count++;
            }
        }
    }
    if (eligible && tail_count > 0) {
        // Split block 0 after its parameters into entry -> header.
        u32 header = ir_block_add(ir);
        U32_Array *entry = &ir->block_instructions[0];
        for (u32 k = param_count; k < entry->count; k++) {
            u32 v = entry->items[k];
            ir->blocks[v] = header;
            u32_array_push(ir->arena, &ir->block_instructions[header], v);
        }
        entry = &ir->block_instructions[0];
        entry->count = param_count;
        u32 jump = ir_value_new(ir, IR_JUMP, IR_VOID, 0);
        ir->a[jump] = header;
        u32_array_push(ir->arena, &ir->block_instructions[0], jump);
        u32 succs[2];
        u32 succ_count = ir_successors(ir, header, succs);
        for (u32 s = 0; s < succ_count; s++) {
            U32_Array *preds = &ir->block_predecessors[succs[s]];
            for (u32 p = 0; p < preds->count; p++) {
                if (preds->items[p] == 0) preds->items[p] = header;
            }
        }
        u32_array_push(ir->arena, &ir->block_predecessors[header], 0);
        // Re-scan non-entry blocks after split to collect tail-call sites.
        u32 *tail_blocks = ARENA_PUSH_ARRAY(scratch.arena, u32, tail_count + 1);
        u32 *tail_calls = ARENA_PUSH_ARRAY(scratch.arena, u32, tail_count + 1);
        u32 *tail_comb1 = ARENA_PUSH_ARRAY(scratch.arena, u32, tail_count + 1);
        u32 *tail_comb2 = ARENA_PUSH_ARRAY(scratch.arena, u32, tail_count + 1);
        u32 *tail_others = ARENA_PUSH_ARRAY(scratch.arena, u32, tail_count + 1);
        u32 *tail_merged = ARENA_PUSH_ARRAY(scratch.arena, u32, tail_count + 1);
        u32 found_tails = 0;
        for (u32 b = 1; b < ir->block_count; b++) {
            u32 call, c1, c2, o1, merged;
            if (tail_match_block(ir, b, procedure, param_count, void_return, ret_type, uses, &acc_op, &acc_type,
                                 &call, &c1, &c2, &o1, &merged)) {
                tail_blocks[found_tails] = b;
                tail_calls[found_tails] = call;
                tail_comb1[found_tails] = c1;
                tail_comb2[found_tails] = c2;
                tail_others[found_tails] = o1;
                tail_merged[found_tails] = merged;
                found_tails++;
                u32_array_push(ir->arena, &ir->block_predecessors[header], b);
            }
        }
        // Create header phis for each parameter and (if needed) the accumulator.
        u32 param_phis[16];
        u32 pred_count = 1 + found_tails;
        for (u32 p = 0; p < param_count; p++) {
            u32 phi = ir_value_new(ir, IR_PHI, (Ir_Type)ir->types[param_values[p]], header);
            u32 plist = ir_list_add(ir, pred_count);
            ir->c[phi] = plist;
            ir->extra.items[plist + 1] = param_values[p];
            for (u32 t = 0; t < found_tails; t++) {
                u32 arg = operand(ir, ir->extra.items[ir->c[tail_calls[t]] + 1 + p]);
                ir->extra.items[plist + 2 + t] = arg;
            }
            ir_insert_before(ir, header, p, phi);
            param_phis[p] = phi;
        }
        u32 acc_phi = IR_NO_VALUE;
        if (acc_op != IR_NOP) {
            u32 id_val = ir_constant_new(ir, acc_type, tail_accumulator_identity(acc_op));
            acc_phi = ir_value_new(ir, IR_PHI, acc_type, header);
            u32 plist = ir_list_add(ir, pred_count);
            ir->c[acc_phi] = plist;
            ir->extra.items[plist + 1] = id_val;
            for (u32 t = 0; t < found_tails; t++) {
                if (tail_comb1[t] != IR_NO_VALUE) {
                    ir->a[tail_comb1[t]] = acc_phi;
                    ir->b[tail_comb1[t]] = tail_others[t];
                    u32 acc_next = tail_comb2[t] != IR_NO_VALUE ? tail_comb2[t] : tail_comb1[t];
                    ir->extra.items[plist + 2 + t] = acc_next;
                } else {
                    ir->extra.items[plist + 2 + t] = acc_phi;
                }
            }
            ir_insert_before(ir, header, param_count, acc_phi);
        }
        // Rewrite uses of original parameters in all non-entry blocks to their header phis.
        for (u32 b = 1; b < ir->block_count; b++) {
            U32_Array *list = &ir->block_instructions[b];
            for (u32 k = 0; k < list->count; k++) {
                u32 v = list->items[k];
                const Ir_Op_Info *info = &ir_op_info[ir->ops[v]];
                for (u32 p = 0; p < param_count; p++) {
                    u32 orig = param_values[p];
                    u32 repl = param_phis[p];
                    if (info->a == IR_FIELD_VALUE && ir->a[v] == orig) ir->a[v] = repl;
                    if (info->b == IR_FIELD_VALUE && ir->b[v] == orig) ir->b[v] = repl;
                    if (info->c == IR_FIELD_VALUE && ir->c[v] == orig) ir->c[v] = repl;
                    if (info->c == IR_FIELD_LIST && ir->c[v] != IR_NO_VALUE) {
                        u32 first = (b == header && ir->ops[v] == IR_PHI) ? 1 : 0;
                        u32 count = ir->extra.items[ir->c[v]];
                        for (u32 i = first; i < count; i++) {
                            if (ir->extra.items[ir->c[v] + 1 + i] == orig) ir->extra.items[ir->c[v] + 1 + i] = repl;
                        }
                    }
                }
            }
        }
        // Rewrite tail-call blocks into jumps to header.
        for (u32 t = 0; t < found_tails; t++) {
            u32 tb = tail_blocks[t];
            u32 call = tail_calls[t];
            if (tail_merged[t] != IR_NO_VALUE) edge_remove(ir, tb, tail_merged[t]);
            U32_Array *list = &ir->block_instructions[tb];
            u32 term = list->items[list->count - 1];
            ir->ops[call] = IR_NOP;
            ir->replacements[call] = IR_NO_VALUE;
            ir->ops[term] = IR_JUMP;
            ir->a[term] = header;
            ir->b[term] = IR_NO_VALUE;
            ir->c[term] = IR_NO_VALUE;
        }
        // Combine accumulator into every remaining non-tail return.
        if (acc_phi != IR_NO_VALUE) {
            for (u32 b = 1; b < ir->block_count; b++) {
                U32_Array *list = &ir->block_instructions[b];
                if (list->count == 0) continue;
                u32 ret = list->items[list->count - 1];
                if (ir->ops[ret] != IR_RETURN) continue;
                u32 rlist = ir->c[ret];
                u32 rval = ir->extra.items[rlist + 1];
                u32 combined = ir_value_new(ir, acc_op, acc_type, b);
                ir->a[combined] = acc_phi;
                ir->b[combined] = rval;
                ir_insert_before(ir, b, list->count - 1, combined);
                ir->extra.items[rlist + 1] = combined;
            }
        }
        ir_nops_remove(ir);
        result = true;
    }
    scratch_end(scratch);
    return result;
}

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
    bool fits = blocks > 1 && blocks <= IR_CFG_BLOCKS_MOST && ir->block_instructions[0].count > 0 && ir->block_predecessors[0].count == 0;
    if (fits) {
        Temp scratch = scratch_begin(&ir->arena, 1);
        Ir_Cfg cfg;
        ir_cfg_compute(ir, scratch.arena, &cfg);
        u8 *cyclic = cfg.block_cyclic;
        bool any = cfg.loop_count > 0;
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
            for (u32 b = 0; b < blocks; b++) {
                if (!cyclic[b]) continue;
                U32_Array *list = &ir->block_instructions[b];
                for (u32 k = 0; k < list->count; k++) {
                    IR_FOR_EACH_OPERAND(ir, list->items[k], op_val, {
                        if (op_val < original && hoist_wanted(ir, op_val)) reads[groups[op_val]]++;
                    });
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
                    const Ir_Op_Info *info = &ir_op_info[op];
                    // hoisted can move the arrays of the values: its result goes to a
                    // local first, since C does not order the address of the left side
                    // against the call.
                    u32 copy = IR_NO_VALUE;
                    if (info->a == IR_FIELD_VALUE) {
                        copy = hoisted(ir, ir->a[v], copies, chosen, groups);
                        ir->a[v] = copy;
                    }
                    if (info->b == IR_FIELD_VALUE && op != IR_CONVERT) {
                        copy = hoisted(ir, ir->b[v], copies, chosen, groups);
                        ir->b[v] = copy;
                    }
                    if (info->c == IR_FIELD_VALUE) {
                        copy = hoisted(ir, ir->c[v], copies, chosen, groups);
                        ir->c[v] = copy;
                    }
                    if (info->c == IR_FIELD_LIST) {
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
    for (u32 block = 0; block < ir->block_count; block++) {
        U32_Array *list = &ir->block_instructions[block];
        for (u32 k = 0; k < list->count; k++) {
            u32 v = list->items[k];
            Ir_Op op = (Ir_Op)ir->ops[v];
            bool plain_write = op == IR_ZERO || (op == IR_STORE && !(ir->b2[v] & STORE_VOLATILE));
            u32 destination = plain_write ? operand(ir, ir->a[v]) : IR_NO_VALUE;
            bool seen = false;
            IR_FOR_EACH_OPERAND(ir, v, x, {
                if (x < n && unread[x]) {
                    if (x == destination && !seen) seen = true;
                    else unread[x] = 0;
                }
            });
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
    ir_nops_remove(ir);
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
    for (u32 b = 0; b < ir->block_count; b++) {
        U32_Array *list = &ir->block_instructions[b];
        for (u32 k = 0; k < list->count; k++) {
            IR_FOR_EACH_OPERAND(ir, list->items[k], x, {
                if (x < ir->count) uses[x]++;
            });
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
            IR_FOR_EACH_OPERAND(ir, v, x, {
                if (slot_offset(ir, slot, x, &offset)) result = false;
            });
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
                Vector_Op vop = (Vector_Op)ir->b2[v];
                bool shift = vop == VECTOR_SHIFT_LEFT || vop == VECTOR_SHIFT_RIGHT;
                u32 left = vector_emit(ir, &out, scratch.arena, IR_VECTOR_LOAD, IR_V128, block, operand(ir, ir->b[v]), IR_NO_VALUE, IR_NO_VALUE, 0);
                u32 right = shift ? operand(ir, ir->c[v]) : vector_emit(ir, &out, scratch.arena, IR_VECTOR_LOAD, IR_V128, block, operand(ir, ir->c[v]), IR_NO_VALUE, IR_NO_VALUE, 0);
                u32 value = vector_emit(ir, &out, scratch.arena, IR_VECTOR_VALUE, IR_V128, block, left, right, ir->types[v], ir->b2[v]);
                vector_emit(ir, &out, scratch.arena, IR_VECTOR_STORE, IR_VOID, block, operand(ir, ir->a[v]), value, IR_NO_VALUE, 0);
                ir->ops[v] = IR_NOP;
                ir->replacements[v] = IR_NO_VALUE;
                changed = true;
                any = true;
            } else if (ir->ops[v] == IR_VECTOR_MASK && ir->b2[v] == 0) {
                u32 vec = vector_emit(ir, &out, scratch.arena, IR_VECTOR_LOAD, IR_V128, block, operand(ir, ir->a[v]), IR_NO_VALUE, IR_NO_VALUE, 0);
                ir->a[v] = vec;
                ir->b2[v] = 1;
                u32_array_push(scratch.arena, &out, v);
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
u8 *pure_loads_find(Ir *ir, Program *program, Arena *arena) {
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
    for (u32 block = 0; block < ir->block_count && any; block++) {
        U32_Array *list = &ir->block_instructions[block];
        for (u32 k = 0; k < list->count; k++) {
            u32 v = list->items[k];
            Ir_Op op = (Ir_Op)ir->ops[v];
            IR_FOR_EACH_OPERAND(ir, v, x, {
                if (x < n && roots[x] != IR_NO_VALUE) {
                    bool read = (op == IR_LOAD && !(ir->b2[v] & LOAD_VOLATILE) && ir->c[v] == IR_NO_VALUE && operand(ir, ir->a[v]) == x) ||
                                (op == IR_VECTOR_LOAD && ir->c[v] == IR_NO_VALUE && operand(ir, ir->a[v]) == x) ||
                                (op == IR_COPY && operand(ir, ir->b[v]) == x && operand(ir, ir->a[v]) != x) ||
                                (op == IR_ADD && roots[v] != IR_NO_VALUE) || op == IR_CALL;
                    if (!read) escaped[roots[x]] = 1;
                }
            });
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

void values_number_with(Ir *ir, Program *program, const Ir_Cfg *cfg, const u8 *pure_loads) {
    if (cfg != NULL && ir->block_count > 0) {
        Temp scratch = scratch_begin(&ir->arena, 1);
        const u8 *pure = pure_loads != NULL ? pure_loads : pure_loads_find(ir, program, scratch.arena);
        // Open addressing of the values that a later one may take; a slot
        // holds the value + 1. Past half full, the numbering stops.
        u32 capacity = 1024;
        while (capacity < 2 * ir->count && capacity < NUMBERING_SLOTS_MOST) capacity *= 2;
        u32 *slots = ARENA_PUSH_ARRAY(scratch.arena, u32, capacity);
        u32 used = 0;
        for (u32 i = 0; i < cfg->count; i++) {
            u32 block = cfg->order[i];
            U32_Array *list = &ir->block_instructions[block];
            for (u32 k = 0; k < list->count; k++) {
                u32 v = list->items[k];
                if (!numbered_op((Ir_Op)ir->ops[v]) && !pure[v]) continue;
                u32 slot = numbering_hash(ir, v) & (capacity - 1);
                u32 found = IR_NO_VALUE;
                while (slots[slot] != 0 && found == IR_NO_VALUE) {
                    u32 w = slots[slot] - 1;
                    if (ir->ops[w] != IR_NOP && numbering_equal(ir, v, w) && ir_cfg_dominates(cfg, ir->blocks[w], block)) found = w;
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
        ir_nops_remove(ir);
        ir_resolve_operands(ir);
        scratch_end(scratch);
    }
}

void values_number(Ir *ir, Program *program) {
    if (ir->block_count > 0 && ir->block_count <= IR_CFG_BLOCKS_MOST) {
        Temp scratch = scratch_begin(&ir->arena, 1);
        Ir_Cfg cfg;
        ir_cfg_compute(ir, scratch.arena, &cfg);
        values_number_with(ir, program, &cfg, NULL);
        scratch_end(scratch);
    }
}

// Loop-invariant motion: for a loop header whose one block from outside the
// loop ends with a jump to it (its preheader), each pure instruction of the
// loop whose operands all come from outside the loop moves to the end of the
// preheader. Only instructions that cannot trap move: the loop may run zero
// times.
#define INVARIANTS_MOST 16

void invariants_hoist_with(Ir *ir, Program *program, const Ir_Cfg *cfg, const u8 *pure_loads) {
    if (cfg != NULL && cfg->loop_count > 0) {
        Temp scratch = scratch_begin(&ir->arena, 1);
        const u8 *pure = pure_loads != NULL ? pure_loads : pure_loads_find(ir, program, scratch.arena);
        u32 pure_count = ir->count;
        // Inner loops first: headers in reverse RPO order.
        u8 *header_bases = ARENA_PUSH_ARRAY(scratch.arena, u8, ir->count + 1);
        for (u32 l = cfg->loop_count; l > 0; l--) {
            u32 loop = l - 1;
            if (cfg->loop_outside_count[loop] != 1) continue;
            u32 outside = cfg->loop_outside[loop];
            u32 last = terminator(ir, outside);
            if (last == IR_NO_VALUE || ir->ops[last] != IR_JUMP) continue;
            // Detect store-free loops so invariant non-volatile loads from
            // pointers unconditionally dereferenced in the header can hoist.
            u32 header = cfg->loop_headers[loop];
            bool store_free = true;
            for (u32 j = 0; j < cfg->count && store_free; j++) {
                u32 block = cfg->order[j];
                if (!ir_cfg_in_loop(cfg, loop, block)) continue;
                U32_Array *list = &ir->block_instructions[block];
                for (u32 k = 0; k < list->count && store_free; k++) {
                    u32 w = list->items[k];
                    Ir_Op op = (Ir_Op)ir->ops[w];
                    if (op == IR_STORE || op == IR_VECTOR_STORE || op == IR_COPY || op == IR_ZERO || op == IR_CALL ||
                        op == IR_CALL_INDIRECT || op == IR_SYSCALL || op == IR_ATOMIC || op == IR_FENCE ||
                        (op == IR_LOAD && (ir->b2[w] & LOAD_VOLATILE))) {
                        store_free = false;
                    }
                }
            }
            if (store_free) {
                memset(header_bases, 0, pure_count + 1);
                U32_Array *hlist = &ir->block_instructions[header];
                for (u32 k = 0; k < hlist->count; k++) {
                    u32 w = hlist->items[k];
                    if (ir->ops[w] == IR_LOAD && !(ir->b2[w] & LOAD_VOLATILE) && ir->c[w] == IR_NO_VALUE) {
                        u32 base = operand(ir, ir->a[w]);
                        if (base < pure_count) header_bases[base] = 1;
                    }
                }
            }
            // The instructions of the loop in the order of the blocks, so an
            // invariant that reads an invariant before it moves after it.
            u32 moved = 0;
            for (u32 j = 0; j < cfg->count && moved < INVARIANTS_MOST; j++) {
                u32 block = cfg->order[j];
                if (!ir_cfg_in_loop(cfg, loop, block)) continue;
                U32_Array *list = &ir->block_instructions[block];
                u32 kept = 0;
                for (u32 k = 0; k < list->count; k++) {
                    u32 v = list->items[k];
                    bool safe_load = store_free && ir->ops[v] == IR_LOAD && !(ir->b2[v] & LOAD_VOLATILE) && ir->c[v] == IR_NO_VALUE &&
                                     (block == header || (operand(ir, ir->a[v]) < pure_count && header_bases[operand(ir, ir->a[v])]));
                    bool invariant = (numbered_op((Ir_Op)ir->ops[v]) || (v < pure_count && pure[v]) || safe_load) && moved < INVARIANTS_MOST;
                    if (invariant) {
                        IR_FOR_EACH_OPERAND(ir, v, x, {
                            bool constant_like = ir->ops[x] == IR_CONSTANT || ir->ops[x] == IR_DATA || ir->ops[x] == IR_PROCEDURE || ir->ops[x] == IR_SLOT;
                            if (!constant_like && ir_cfg_in_loop(cfg, loop, ir->blocks[x])) invariant = false;
                        });
                    }
                    if (invariant) {
                        U32_Array *target = &ir->block_instructions[outside];
                        ir_insert_before(ir, outside, target->count - 1, v);
                        ir->blocks[v] = outside;
                        moved++;
                        list = &ir->block_instructions[block];
                    } else {
                        list->items[kept++] = v;
                    }
                }
                list->count = kept;
            }
            // Reassociate folded indexed memory accesses `[base + (inv + var) * scale]`
            // into `[(base + inv * scale) + var * scale]` with the invariant shifted base
            // hoisted into the preheader (exact in 64-bit modular arithmetic).
            u32 hoist_bases[16];
            u32 hoist_invs[16];
            u32 hoist_scales[16];
            u32 hoist_results[16];
            u32 hoist_count = 0;
            for (u32 j = 0; j < cfg->count; j++) {
                u32 block = cfg->order[j];
                if (!ir_cfg_in_loop(cfg, loop, block)) continue;
                U32_Array *list = &ir->block_instructions[block];
                for (u32 k = 0; k < list->count; k++) {
                    u32 v = list->items[k];
                    Ir_Op op = (Ir_Op)ir->ops[v];
                    if (op != IR_LOAD && op != IR_STORE && op != IR_VECTOR_LOAD && op != IR_VECTOR_STORE) continue;
                    if (ir->c[v] == IR_NO_VALUE) continue;
                    u32 base = operand(ir, ir->a[v]);
                    u32 idx = operand(ir, ir->c[v]);
                    if (base >= ir->count || idx >= ir->count || ir->ops[base] == IR_SLOT) continue;
                    bool base_const = ir->ops[base] == IR_CONSTANT || ir->ops[base] == IR_DATA || ir->ops[base] == IR_PROCEDURE;
                    if (!base_const && ir_cfg_in_loop(cfg, loop, ir->blocks[base])) continue;
                    if (ir->ops[idx] != IR_ADD || ir->types[idx] != IR_64 || !ir_cfg_in_loop(cfg, loop, ir->blocks[idx])) continue;
                    u32 ia = operand(ir, ir->a[idx]);
                    u32 ib = operand(ir, ir->b[idx]);
                    if (ia >= ir->count || ib >= ir->count || is_constant(ir, ia) || is_constant(ir, ib)) continue;
                    bool ia_in = ir_cfg_in_loop(cfg, loop, ir->blocks[ia]);
                    bool ib_in = ir_cfg_in_loop(cfg, loop, ir->blocks[ib]);
                    if (ia_in == ib_in) continue;
                    u32 inv = ia_in ? ib : ia;
                    u32 var = ia_in ? ia : ib;
                    u32 scale = (u32)(ir->b2[v] >> ADDRESS_SCALE_SHIFT);
                    u32 shifted = IR_NO_VALUE;
                    for (u32 h = 0; h < hoist_count && shifted == IR_NO_VALUE; h++) {
                        if (hoist_bases[h] == base && hoist_invs[h] == inv && hoist_scales[h] == scale) shifted = hoist_results[h];
                    }
                    if (shifted == IR_NO_VALUE && hoist_count < 16) {
                        u32 addend = inv;
                        if (scale > 0) {
                            u32 sc = ir_constant_new(ir, IR_64, (i64)scale);
                            u32 sh = ir_value_new(ir, IR_SHIFT_LEFT, IR_64, outside);
                            ir->a[sh] = inv;
                            ir->b[sh] = sc;
                            ir->c[sh] = 64;
                            ir_insert_before(ir, outside, ir->block_instructions[outside].count - 1, sh);
                            addend = sh;
                        }
                        shifted = ir_value_new(ir, IR_ADD, IR_64, outside);
                        ir->a[shifted] = base;
                        ir->b[shifted] = addend;
                        ir_insert_before(ir, outside, ir->block_instructions[outside].count - 1, shifted);
                        hoist_bases[hoist_count] = base;
                        hoist_invs[hoist_count] = inv;
                        hoist_scales[hoist_count] = scale;
                        hoist_results[hoist_count] = shifted;
                        hoist_count++;
                        list = &ir->block_instructions[block];
                    }
                    if (shifted != IR_NO_VALUE) {
                        ir->a[v] = shifted;
                        ir->c[v] = var;
                    }
                }
            }
        }
        scratch_end(scratch);
    }
}

void invariants_hoist(Ir *ir, Program *program) {
    if (ir->block_count > 1 && ir->block_count <= IR_CFG_BLOCKS_MOST) {
        Temp scratch = scratch_begin(&ir->arena, 1);
        Ir_Cfg cfg;
        ir_cfg_compute(ir, scratch.arena, &cfg);
        invariants_hoist_with(ir, program, &cfg, NULL);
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
    // Lower remaining non-volatile 16-byte copies to a single 128-bit vector
    // load/store pair so both ends participate in indexed address folding.
    for (u32 block = 0; block < ir->block_count; block++) {
        for (u32 k = 0; k < ir->block_instructions[block].count; k++) {
            u32 v = ir->block_instructions[block].items[k];
            if (ir->ops[v] != IR_COPY || (ir->b2[v] & COPY_VOLATILE) || ir->c[v] != 16) continue;
            u32 dst = operand(ir, ir->a[v]);
            u32 src = operand(ir, ir->b[v]);
            u32 vec = value_append(ir, IR_VECTOR_LOAD, IR_V128, block);
            ir->a[vec] = src;
            ir_insert_before(ir, block, k, vec);
            k++;
            ir->ops[v] = IR_VECTOR_STORE;
            ir->types[v] = IR_VOID;
            ir->a[v] = dst;
            ir->b[v] = vec;
            ir->c[v] = IR_NO_VALUE;
            ir->b2[v] = 0;
            ir->constants[v] = 0;
        }
    }
    Temp scratch = scratch_begin(&ir->arena, 1);
    // Track values that have uses other than the address operand of a load/store
    // so an already-live sum (e.g. a returned pointer) is not unfolded into two
    // separate live registers.
    u8 *other_use = ARENA_PUSH_ARRAY(scratch.arena, u8, ir->count + 1);
    for (u32 block = 0; block < ir->block_count; block++) {
        U32_Array *list = &ir->block_instructions[block];
        for (u32 k = 0; k < list->count; k++) {
            u32 w = list->items[k];
            bool is_mem = ir->ops[w] == IR_LOAD || ir->ops[w] == IR_STORE || ir->ops[w] == IR_VECTOR_LOAD || ir->ops[w] == IR_VECTOR_STORE;
            u32 addr_op = is_mem ? operand(ir, ir->a[w]) : IR_NO_VALUE;
            bool skipped = false;
            IR_FOR_EACH_OPERAND(ir, w, x, {
                if (is_mem && !skipped && x == addr_op) {
                    skipped = true;
                } else if (x < ir->count) {
                    other_use[x] = 1;
                }
            });
        }
    }
    bool folded = false;
    for (u32 block = 0; block < ir->block_count; block++) {
        U32_Array *list = &ir->block_instructions[block];
        for (u32 k = 0; k < list->count; k++) {
            u32 v = list->items[k];
            bool is_mem = ir->ops[v] == IR_LOAD || ir->ops[v] == IR_STORE || ir->ops[v] == IR_VECTOR_LOAD || ir->ops[v] == IR_VECTOR_STORE;
            if (!is_mem || ir->c[v] != IR_NO_VALUE) continue;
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
            // of the addition is the index (unless the sum itself stays live).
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
                } else if (values && !other_use[address]) {
                    address = a;
                    index = b;
                    scale = 0;
                }
                peeled = index != IR_NO_VALUE ? constant_peel(ir, address, &displacement) : IR_NO_VALUE;
                while (peeled != IR_NO_VALUE) {
                    address = peeled;
                    peeled = constant_peel(ir, address, &displacement);
                }
                // Distribute (j +- c) * scale into displacement +- c * scale.
                if (index != IR_NO_VALUE && index < ir->count && (ir->ops[index] == IR_ADD || ir->ops[index] == IR_SUBTRACT) &&
                    ir->types[index] == IR_64) {
                    u32 ia = operand(ir, ir->a[index]);
                    u32 ib = operand(ir, ir->b[index]);
                    if (is_constant(ir, ib) && ia < ir->count && ir->ops[ia] != IR_CONSTANT) {
                        i64 c = ir->constants[ib];
                        if (c >= -1000000 && c <= 1000000) {
                            i64 delta = (ir->ops[index] == IR_ADD ? c : -c) * ((i64)1 << scale);
                            i64 next_disp = displacement + delta;
                            if (next_disp >= (i64)-2147483647 - 1 && next_disp <= (i64)2147483647) {
                                index = ia;
                                displacement = next_disp;
                            }
                        }
                    }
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

// The private slots: each use of the address of the slot is the address of
// a load or a store of the slot itself, or an argument in memory of a direct
// call, which the callee only reads. No pointer can then reach the slot: only
// its own stores write it, and no call does. Gives 1 for each such slot.
static u8 *private_slots_find(Ir *ir, Program *program, Arena *arena) {
    u32 n = ir->count;
    u8 *result = ARENA_PUSH_ARRAY(arena, u8, n + 1);
    for (u32 v = 0; v < n; v++) result[v] = ir->ops[v] == IR_SLOT;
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
                if (op == IR_CALL || op == IR_CALL_INDIRECT) {
                    if (op == IR_CALL_INDIRECT) {
                        u32 x = operand(ir, ir->a[v]);
                        if (x < n && ir->ops[x] == IR_SLOT) result[x] = 0;
                    }
                    u32 hidden = ir->b[v] == IR_NO_VALUE ? IR_NO_VALUE : operand(ir, ir->b[v]);
                    if (hidden < n && ir->ops[hidden] == IR_SLOT) result[hidden] = 0;
                }
                continue;
            }
            bool addressed = (op == IR_LOAD && !(ir->b2[v] & LOAD_VOLATILE)) ||
                             (op == IR_STORE && !(ir->b2[v] & STORE_VOLATILE)) ||
                             op == IR_VECTOR_LOAD || op == IR_VECTOR_STORE;
            u32 address = addressed ? operand(ir, ir->a[v]) : IR_NO_VALUE;
            u32 seen_address = 0;
            IR_FOR_EACH_OPERAND(ir, v, x, {
                if (x < n && ir->ops[x] == IR_SLOT) {
                    // The address operand once; any other place of the slot is an escape.
                    if (x == address && seen_address == 0) seen_address = 1;
                    else result[x] = 0;
                }
            });
        }
    }
    return result;
}

// Whether the instruction may write the memory of the key. A private slot
// meets only the stores to itself.
static bool access_clobbers(Ir *ir, u32 w, const Ir_Access *key, const u8 *private_slots) {
    Ir_Op op = (Ir_Op)ir->ops[w];
    bool result = false;
    bool private_key = key->base < ir->count && private_slots[key->base];
    if (private_key) {
        if (op == IR_STORE || op == IR_VECTOR_STORE) {
            Ir_Access written;
            ir_access_of(ir, w, &written);
            bool vol = op == IR_STORE && (ir->b2[w] & STORE_VOLATILE) != 0;
            result = vol || (written.base == key->base && !ir_access_apart(ir, &written, key));
        } else if (op == IR_FENCE || op == IR_ATOMIC || (op == IR_LOAD && (ir->b2[w] & LOAD_VOLATILE))) {
            result = true;
        }
    } else if (op == IR_STORE || op == IR_VECTOR_STORE) {
        // A store to a private slot reaches no other memory; a volatile store
        // acts as a barrier.
        Ir_Access written;
        ir_access_of(ir, w, &written);
        bool private_store = written.base < ir->count && private_slots[written.base];
        bool vol = op == IR_STORE && (ir->b2[w] & STORE_VOLATILE) != 0;
        result = vol || (!private_store && !ir_access_apart(ir, &written, key));
    } else if (op == IR_LOAD || op == IR_VECTOR_LOAD) {
        result = op == IR_LOAD && (ir->b2[w] & LOAD_VOLATILE) != 0;
    } else if (op == IR_BOUNDS || op == IR_JUMP || op == IR_BRANCH || op == IR_RETURN || op == IR_TRAP || op == IR_DIVIDE ||
               op == IR_REMAINDER || op == IR_PARAMETER) {
        result = false;
    } else {
        result = ir_has_effect(ir, w);
    }
    return result;
}

static bool block_clobbers(Ir *ir, u32 block, u32 from, u32 to, const Ir_Access *key, const u8 *private_slots) {
    U32_Array *list = &ir->block_instructions[block];
    bool result = false;
    for (u32 k = from; k < to && k < list->count && !result; k++) result = access_clobbers(ir, list->items[k], key, private_slots);
    return result;
}

void loads_forward_with(Ir *ir, Program *program, const Ir_Cfg *cfg) {
    u32 blocks = ir->block_count;
    if (cfg != NULL && blocks > 0 && blocks <= LOADS_FORWARD_BLOCKS_MOST) {
        Temp scratch = scratch_begin(&ir->arena, 1);
        u8 *private_slots = private_slots_find(ir, program, scratch.arena);
        u32 *forward = ARENA_PUSH_ARRAY(scratch.arena, u32, blocks + 1);  // stamps
        u32 *backward = ARENA_PUSH_ARRAY(scratch.arena, u32, blocks + 1);
        u32 *stack = ARENA_PUSH_ARRAY(scratch.arena, u32, blocks + 1);
        u32 stamp = 0;
        bool any = false;
        for (u32 i = 0; i < cfg->count; i++) {
            u32 block = cfg->order[i];
            U32_Array *list = &ir->block_instructions[block];
            for (u32 k = 0; k < list->count; k++) {
                u32 load = list->items[k];
                bool is_load = (ir->ops[load] == IR_LOAD && !(ir->b2[load] & LOAD_VOLATILE)) || ir->ops[load] == IR_VECTOR_LOAD;
                if (!is_load) continue;
                Ir_Access key;
                ir_access_of(ir, load, &key);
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
                        bool same = (op == IR_LOAD && !(ir->b2[w] & LOAD_VOLATILE)) || (op == IR_STORE && !(ir->b2[w] & STORE_VOLATILE)) ||
                                    op == IR_VECTOR_LOAD || op == IR_VECTOR_STORE;
                        Ir_Access other;
                        if (same) ir_access_of(ir, w, &other);
                        if (same && ir_access_same(&other, &key)) {
                            found = w;
                            found_block = at;
                            found_place = j - 1;
                        } else if (access_clobbers(ir, w, &key, private_slots)) {
                            stopped = true;
                        }
                    }
                    if (found == IR_NO_VALUE && !stopped) {
                        u32 up = cfg->idom[at];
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
                    u32 count = ir_successors(ir, found_block, targets);
                    for (u32 t = 0; t < count; t++) {
                        if (targets[t] != found_block && forward[targets[t]] != stamp) {
                            forward[targets[t]] = stamp;
                            stack[depth_stack++] = targets[t];
                        }
                    }
                    while (depth_stack > 0) {
                        u32 b = stack[--depth_stack];
                        count = ir_successors(ir, b, targets);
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
                    u32 value = (ir->ops[found] == IR_LOAD || ir->ops[found] == IR_VECTOR_LOAD) ? found : operand(ir, ir->b[found]);
                    replace(ir, load, value);
                    any = true;
                }
            }
        }
        if (any) {
            ir_nops_remove(ir);
            ir_resolve_operands(ir);
        }
        scratch_end(scratch);
    }
}

void loads_forward(Ir *ir, Program *program) {
    u32 blocks = ir->block_count;
    if (blocks > 0 && blocks <= LOADS_FORWARD_BLOCKS_MOST) {
        Temp scratch = scratch_begin(&ir->arena, 1);
        Ir_Cfg cfg;
        ir_cfg_compute(ir, scratch.arena, &cfg);
        loads_forward_with(ir, program, &cfg);
        scratch_end(scratch);
    }
}
