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
    return type == IR_S8 || type == IR_U8 ? 1 : type == IR_S16 || type == IR_U16 ? 2 : type == IR_S32 || type == IR_U32 || type == IR_F32 ? 4 : 8;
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
            if ((op == IR_LOAD || op == IR_STORE) && slot_offset(ir, slot, ir->a[v], &offset)) {
                Ir_Type type = op == IR_LOAD ? (Ir_Type)ir->types[v] : (Ir_Type)ir->types[operand(ir, ir->b[v])];
                if (op == IR_STORE && (operand(ir, ir->b[v]) == slot)) result = false;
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
                if (op == IR_STORE) {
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
                if (op == IR_STORE && slot_offset(ir, slot, ir->a[v], &offset)) {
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
                if (op == IR_STORE && slot_offset(ir, slot, ir->a[v], &offset)) {
                    u32 value = operand(ir, ir->b[v]);
                    current[field_of(&p, offset, (Ir_Type)ir->types[value])] = value;
                    ir->ops[v] = IR_NOP;
                } else if (op == IR_ZERO && operand(ir, ir->a[v]) == slot) {
                    for (u32 f = 0; f < p.field_count; f++) current[f] = p.end[f * ir->block_count + block] - 1;
                    ir->ops[v] = IR_NOP;
                } else if (op == IR_LOAD && slot_offset(ir, slot, ir->a[v], &offset)) {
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

void optimize(Ir *ir) {
    Temp scratch = scratch_begin(&ir->arena, 1);
    scalar_replace(ir, scratch.arena);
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
