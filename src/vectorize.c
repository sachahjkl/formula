// The vectorisation of simple counted loops in the release mode
// (src/md/infrastructure/compiler_architecture.md, "Loop vectorisation"):
// a loop of a header and one body block, whose body loads and stores
// elements at the counter, with operations lane by lane between them, gets
// a loop of SSE2 vectors before it. The scalar loop runs the rest, and all
// of it when a stored range is near another range of the loop.
#include "ir.h"

#define VECTOR_ACCESSES_MOST 16
#define VECTOR_CHECKS_MOST 8
#define VECTOR_BOUNDS_MOST 4
#define VECTOR_INVARIANTS_MOST 8

// The kinds of the values of a candidate loop, in Vector_Loop.kinds.
enum {
    LANE_NONE = 0,    // outside the loop: an invariant
    LANE_HEADER,      // the phi of the counter, its comparison, the branch
    LANE_VECTOR,      // a load or an operation: one vector in the new loop
    LANE_INDEX,       // the counter plus an invariant, read as the index of an address
    LANE_STEP,        // the counter plus 1
    LANE_OTHER,       // a store, a bounds check, the jump
    LANE_UNUSED,      // a value with no effect that nothing of the body reads: no vector form
};

typedef struct Vector_Access {
    u32 value;
    u32 base;         // the base of the address, an invariant
    u32 addend;       // the invariant that the index adds to the counter, or IR_NO_VALUE
    i64 displacement;
    bool store;
} Vector_Access;

typedef struct Vector_Loop {
    u32 header;
    u32 body;
    u32 preheader;
    u32 counter;      // the phi
    u32 start;        // its value from the preheader
    u32 limit;        // the bound of the comparison
    u8 limit_signed;
    u32 lane_size;    // the first lane sets it; each other one has it
    u32 copies;       // the vectors of a turn of the unrolled loop: 4, 2, or 1 for none
    u32 invariant_count;
    Vector_Access accesses[VECTOR_ACCESSES_MOST];
    u32 access_count;
    u32 lengths[VECTOR_BOUNDS_MOST];
    u32 length_count;
    u8 *kinds;        // by value, below kind_count
    u32 kind_count;
} Vector_Loop;

static bool lane_scalar_type(Ir_Type type) {
    return type == IR_F64 || type == IR_F32 || type == IR_64 || type == IR_S32 || type == IR_U32;
}

// The operation of a lane for an instruction of the body, or false.
static bool lane_vector_op(Ir_Op op, Ir_Type type, Vector_Op *operation) {
    bool result = true;
    if (ir_type_is_float(type)) {
        switch (op) {
        case IR_ADD: *operation = VECTOR_ADD; break;
        case IR_SUBTRACT: *operation = VECTOR_SUBTRACT; break;
        case IR_MULTIPLY: *operation = VECTOR_MULTIPLY; break;
        case IR_DIVIDE: *operation = VECTOR_DIVIDE; break;
        default: result = false; break;
        }
    } else {
        // SSE2 has no product of 32-bit or 64-bit lanes.
        switch (op) {
        case IR_ADD: *operation = VECTOR_ADD; break;
        case IR_SUBTRACT: *operation = VECTOR_SUBTRACT; break;
        case IR_AND: *operation = VECTOR_AND; break;
        case IR_OR: *operation = VECTOR_OR; break;
        case IR_XOR: *operation = VECTOR_XOR; break;
        default: result = false; break;
        }
    }
    return result;
}

static u8 lane_kind(Vector_Loop *loop, u32 value) {
    return value < loop->kind_count ? loop->kinds[value] : LANE_NONE;
}

static bool lane_invariant(Ir *ir, Vector_Loop *loop, u32 value) {
    return value < ir->count && lane_kind(loop, value) == LANE_NONE;
}

// A lane of the size of the loop: the first one sets it.
static bool lane_fits(Vector_Loop *loop, Ir_Type type) {
    bool result = lane_scalar_type(type);
    u32 size = type == IR_F64 || type == IR_64 ? 8 : 4;
    if (result && loop->lane_size == 0) loop->lane_size = size;
    return result && loop->lane_size == size;
}

// An operand of an operation or of a store: a vector of the loop, or an
// invariant that the vector loop broadcasts.
static bool lane_operand(Ir *ir, Vector_Loop *loop, u32 value) {
    bool result = value < ir->count && (lane_kind(loop, value) == LANE_VECTOR || lane_invariant(ir, loop, value));
    if (result && lane_kind(loop, value) == LANE_NONE) {
        loop->invariant_count++;
        result = loop->invariant_count <= VECTOR_INVARIANTS_MOST;
    }
    return result;
}

// A load or a store at the counter: [base + displacement + index * size],
// where the index is the counter or the counter plus an invariant. A
// constant addend joins the displacement.
static bool lane_access(Ir *ir, Vector_Loop *loop, u32 v, Ir_Type type, bool store) {
    bool result = loop->access_count < VECTOR_ACCESSES_MOST && lane_fits(loop, type) && ir->c[v] != IR_NO_VALUE;
    u32 base = operand(ir, ir->a[v]);
    u32 index = result ? operand(ir, ir->c[v]) : IR_NO_VALUE;
    u32 scale = ir->b2[v] >> ADDRESS_SCALE_SHIFT;
    if (result) result = (1u << scale) == loop->lane_size && lane_invariant(ir, loop, base);
    if (result) result = index == loop->counter || lane_kind(loop, index) == LANE_INDEX || lane_kind(loop, index) == LANE_STEP;
    if (result) {
        Vector_Access *access = &loop->accesses[loop->access_count++];
        access->value = v;
        access->base = base;
        access->addend = IR_NO_VALUE;
        access->displacement = ir->constants[v];
        access->store = store;
        if (index != loop->counter) {
            u32 x = operand(ir, ir->a[index]);
            access->addend = x == loop->counter ? operand(ir, ir->b[index]) : x;
        }
        if (is_constant(ir, access->addend)) {
            i64 addend_value = ir->constants[access->addend];
            if (addend_value >= -0x1000000LL && addend_value <= 0x1000000LL) {
                i64 moved = addend_value * (i64)loop->lane_size;
                i64 sum = access->displacement + moved;
                if (sum >= -0x40000000LL && sum <= 0x40000000LL) {
                    access->displacement = sum;
                    access->addend = IR_NO_VALUE;
                }
            }
        }
    }
    return result;
}

// Whether the header and its one body block form a loop of the form, and
// each instruction of the body has a vector form. Fills the loop.
static bool loop_match(Ir *ir, u32 header, Vector_Loop *loop) {
    bool result = header != 0 && ir->block_predecessors[header].count == 2;
    u32 items[3];
    u32 count = 0;
    U32_Array *list = &ir->block_instructions[header];
    for (u32 k = 0; k < list->count && result; k++) {
        u32 v = list->items[k];
        if (ir->ops[v] == IR_NOP) continue;
        if (count == 3) result = false;
        else items[count++] = v;
    }
    result = result && count == 3 && ir->ops[items[0]] == IR_PHI && ir->ops[items[1]] == IR_LESS && ir->ops[items[2]] == IR_BRANCH;
    u32 phi = result ? items[0] : IR_NO_VALUE;
    u32 compare = result ? items[1] : IR_NO_VALUE;
    u32 branch = result ? items[2] : IR_NO_VALUE;
    if (result) {
        result = ir->types[phi] == IR_64 && ir->extra.items[ir->c[phi]] == 2 && operand(ir, ir->a[compare]) == phi &&
                 operand(ir, ir->a[branch]) == compare;
    }
    u32 body = result ? ir->b[branch] : IR_NO_VALUE;
    if (result) result = body != header && ir->c[branch] != header && ir->c[branch] != body && ir->block_predecessors[body].count == 1;
    if (result) {
        u32 last = terminator(ir, body);
        result = last != IR_NO_VALUE && ir->ops[last] == IR_JUMP && ir->a[last] == header;
    }
    U32_Array *predecessors = &ir->block_predecessors[header];
    u32 outside = IR_NO_VALUE;
    u32 outside_index = 0;
    for (u32 p = 0; result && p < 2; p++) {
        if (predecessors->items[p] != body) {
            outside = predecessors->items[p];
            outside_index = p;
        }
    }
    if (result) result = outside != IR_NO_VALUE && outside != header && predecessors->items[1 - outside_index] == body;
    if (result) {
        u32 last = terminator(ir, outside);
        result = last != IR_NO_VALUE && ir->ops[last] == IR_JUMP && ir->a[last] == header;
    }
    U32_Array *body_list = result ? &ir->block_instructions[body] : NULL;
    if (result) {
        loop->header = header;
        loop->body = body;
        loop->preheader = outside;
        loop->counter = phi;
        loop->start = operand(ir, ir->extra.items[ir->c[phi] + 1 + outside_index]);
        loop->limit = operand(ir, ir->b[compare]);
        loop->limit_signed = ir->b2[compare];
        loop->lane_size = 0;
        loop->invariant_count = 0;
        loop->access_count = 0;
        loop->length_count = 0;
        loop->kinds[phi] = LANE_HEADER;
        loop->kinds[compare] = LANE_HEADER;
        loop->kinds[branch] = LANE_HEADER;
        for (u32 k = 0; k < body_list->count; k++) loop->kinds[body_list->items[k]] = LANE_OTHER;
        result = lane_invariant(ir, loop, loop->start) && lane_invariant(ir, loop, loop->limit);
        u32 step = operand(ir, ir->extra.items[ir->c[phi] + 1 + (1 - outside_index)]);
        result = result && step < loop->kind_count && ir->ops[step] == IR_ADD && loop->kinds[step] == LANE_OTHER && ir->types[step] == IR_64 &&
                 operand(ir, ir->a[step]) == phi && is_constant(ir, operand(ir, ir->b[step])) && ir->constants[operand(ir, ir->b[step])] == 1;
        if (result) loop->kinds[step] = LANE_STEP;
    }
    // The body, in order: each value it reads is classified before it.
    bool stores = false;
    for (u32 k = 0; result && k < body_list->count; k++) {
        u32 v = body_list->items[k];
        Ir_Op op = (Ir_Op)ir->ops[v];
        Ir_Type type = (Ir_Type)ir->types[v];
        Vector_Op operation;
        if (op == IR_NOP || loop->kinds[v] == LANE_STEP) continue;
        if (op == IR_JUMP) {
            result = k + 1 == body_list->count;
        } else if (op == IR_LOAD) {
            result = (ir->b2[v] & LOAD_VOLATILE) == 0 && lane_access(ir, loop, v, type, false);
            loop->kinds[v] = LANE_VECTOR;
        } else if (op == IR_STORE) {
            u32 value = operand(ir, ir->b[v]);
            result = (ir->b2[v] & STORE_VOLATILE) == 0 && lane_operand(ir, loop, value) && lane_access(ir, loop, v, (Ir_Type)ir->types[value], true);
            stores = true;
        } else if (op == IR_BOUNDS) {
            u32 length = operand(ir, ir->b[v]);
            result = operand(ir, ir->a[v]) == loop->counter && lane_invariant(ir, loop, length) && loop->length_count < VECTOR_BOUNDS_MOST;
            if (result) loop->lengths[loop->length_count++] = length;
        } else if (op == IR_ADD && type == IR_64 && (operand(ir, ir->a[v]) == loop->counter || operand(ir, ir->b[v]) == loop->counter)) {
            u32 other = operand(ir, ir->a[v]) == loop->counter ? operand(ir, ir->b[v]) : operand(ir, ir->a[v]);
            result = lane_invariant(ir, loop, other);
            loop->kinds[v] = LANE_INDEX;
        } else if (lane_vector_op(op, type, &operation)) {
            result = lane_fits(loop, type) && lane_operand(ir, loop, operand(ir, ir->a[v])) && lane_operand(ir, loop, operand(ir, ir->b[v]));
            loop->kinds[v] = LANE_VECTOR;
        } else if (!has_effect(op) && op != IR_PHI) {
            loop->kinds[v] = LANE_UNUSED;
        } else {
            result = false;
        }
    }
    // An index and the step are read only as the index of an address, and
    // no value of the body reads a value with no vector form.
    for (u32 k = 0; result && k < body_list->count; k++) {
        u32 v = body_list->items[k];
        u32 operands[512];
        u32 operand_count = operands_of(ir, v, operands, 512);
        bool address = ir->ops[v] == IR_LOAD || ir->ops[v] == IR_STORE;
        u32 index = address ? operand(ir, ir->c[v]) : IR_NO_VALUE;
        for (u32 i = 0; i < operand_count && result; i++) {
            u32 x = operands[i];
            u8 kind = lane_kind(loop, x);
            if ((kind == LANE_INDEX || kind == LANE_STEP) && x != index) result = false;
            if (kind == LANE_UNUSED) result = false;
        }
    }
    // The copies of the unrolled loop hold their vectors at once: fewer
    // copies for a body of many vectors, so they fit the 14 xmm registers.
    u32 vector_count = 0;
    for (u32 k = 0; result && k < body_list->count; k++) vector_count += loop->kinds[body_list->items[k]] == LANE_VECTOR;
    loop->copies = vector_count <= 4 ? 4 : vector_count <= 8 ? 2 : 1;
    return result && stores;
}

// Two accesses at the same address in each turn but for their displacements.
static bool access_same_start(Vector_Access *x, Vector_Access *y) {
    return x->base == y->base && x->addend == y->addend;
}

// The checks of the addresses: each store against each other access whose
// start differs by a value. Gives false when a pair is less than 16 bytes
// apart at a constant distance other than 0, so no vector loop can run; a
// pair less than 16 bytes times the copies apart leaves one copy.
static bool checks_plan(Vector_Loop *loop, u32 *pairs, u32 *pair_count) {
    bool result = true;
    *pair_count = 0;
    for (u32 i = 0; i < loop->access_count && result; i++) {
        Vector_Access *s = &loop->accesses[i];
        if (!s->store) continue;
        for (u32 j = 0; j < loop->access_count && result; j++) {
            Vector_Access *x = &loop->accesses[j];
            // Two stores are one pair.
            if (j == i || (x->store && j < i)) continue;
            if (access_same_start(s, x)) {
                i64 distance = s->displacement - x->displacement;
                i64 wide = 16 * (i64)loop->copies;
                if (distance != 0 && distance > -16 && distance < 16) result = false;
                if (distance != 0 && distance > -wide && distance < wide) loop->copies = 1;
            } else if (*pair_count < VECTOR_CHECKS_MOST) {
                pairs[2 * *pair_count] = i;
                pairs[2 * *pair_count + 1] = j;
                (*pair_count)++;
            } else {
                result = false;
            }
        }
    }
    return result;
}

// An instruction of the preheader, before its jump.
static u32 preheader_emit(Ir *ir, u32 block, Ir_Op op, Ir_Type type, u32 a, u32 b, u32 c, u8 b2) {
    u32 result = value_append(ir, op, type, block);
    ir->a[result] = a;
    ir->b[result] = b;
    ir->c[result] = c;
    ir->b2[result] = b2;
    U32_Array *list = &ir->block_instructions[block];
    u32_array_push(ir->arena, list, result);
    list = &ir->block_instructions[block];
    u32 jump = list->items[list->count - 2];
    list->items[list->count - 2] = result;
    list->items[list->count - 1] = jump;
    return result;
}

// An instruction of the preheader, or its value when its operands are
// constants or an identity gives it: the count of a loop of constant
// bounds is then a constant.
static u32 preheader_value(Ir *ir, u32 block, Ir_Op op, Ir_Type type, u32 a, u32 b, u32 c, u8 b2) {
    u32 result = IR_NO_VALUE;
    i64 folded;
    bool a_constant = is_constant(ir, a);
    bool b_constant = b != IR_NO_VALUE && is_constant(ir, b);
    if (op == IR_SELECT && a_constant) {
        result = ir->constants[a] != 0 ? b : c;
    } else if (op != IR_SELECT && a_constant && b_constant &&
               fold_binary(op, type, 64, b2 != 0, ir->constants[a], ir->constants[b], &folded)) {
        result = constant_append(ir, type, canonical(type, folded));
    } else if (op == IR_ADD && a_constant && ir->constants[a] == 0) {
        result = b;
    } else if ((op == IR_ADD || op == IR_SUBTRACT) && b_constant && ir->constants[b] == 0) {
        result = a;
    } else {
        result = preheader_emit(ir, block, op, type, a, b, c, b2);
    }
    return result;
}

static u32 block_emit(Ir *ir, u32 block, Ir_Op op, Ir_Type type, u32 a, u32 b, u32 c, u8 b2) {
    u32 result = value_append(ir, op, type, block);
    ir->a[result] = a;
    ir->b[result] = b;
    ir->c[result] = c;
    ir->b2[result] = b2;
    u32_array_push(ir->arena, &ir->block_instructions[block], result);
    return result;
}

// The address of the element of the counter 0 of an access, less its
// displacement: base + addend * size, computed once in the preheader.
static u32 access_start(Ir *ir, Vector_Loop *loop, u32 *starts, u32 i) {
    Vector_Access *access = &loop->accesses[i];
    for (u32 j = 0; j < i && starts[i] == IR_NO_VALUE; j++) {
        if (starts[j] != IR_NO_VALUE && access_same_start(access, &loop->accesses[j])) starts[i] = starts[j];
    }
    if (starts[i] == IR_NO_VALUE && access->addend == IR_NO_VALUE) starts[i] = access->base;
    if (starts[i] == IR_NO_VALUE) {
        u32 size = constant_append(ir, IR_64, loop->lane_size);
        u32 scaled = preheader_emit(ir, loop->preheader, IR_MULTIPLY, IR_64, access->addend, size, IR_NO_VALUE, 0);
        starts[i] = preheader_emit(ir, loop->preheader, IR_ADD, IR_64, access->base, scaled, IR_NO_VALUE, 0);
    }
    return starts[i];
}

// The vector of an operand of the body: its vector, or the invariant in each
// lane of the type of the reader, so an integer of another width is cut to
// the lane as the scalar operation cuts it.
static u32 lane_vector(Ir *ir, Vector_Loop *loop, u32 *vectors, u32 *broadcasts, u32 *broadcast_count, u32 value, Ir_Type lane) {
    u32 result = IR_NO_VALUE;
    if (lane_kind(loop, value) == LANE_VECTOR) {
        result = vectors[value];
    } else {
        for (u32 i = 0; i < *broadcast_count && result == IR_NO_VALUE; i++) {
            if (broadcasts[3 * i] == value && broadcasts[3 * i + 2] == (u32)lane) result = broadcasts[3 * i + 1];
        }
        if (result == IR_NO_VALUE) {
            result = preheader_emit(ir, loop->preheader, IR_VECTOR_BROADCAST, IR_V128, value, IR_NO_VALUE, lane, 0);
            broadcasts[3 * *broadcast_count] = value;
            broadcasts[3 * *broadcast_count + 1] = result;
            broadcasts[3 * *broadcast_count + 2] = lane;
            (*broadcast_count)++;
        }
    }
    return result;
}

static u32 access_of(Vector_Loop *loop, u32 v) {
    u32 result = 0;
    for (u32 i = 0; i < loop->access_count; i++) {
        if (loop->accesses[i].value == v) result = i;
    }
    return result;
}

// A vector loop of a header and a body, from the first counter to the
// last, a multiple of the lanes times the copies apart, then to the exit.
// The body has the copies of each instruction of the scalar body together,
// the copy k at 16 * k bytes more, so the copies hold other registers and
// overlap; the instructions keep their order.
typedef struct Vector_Emit {
    u32 *starts;
    u32 *vectors;     // by value of the scalar body and copy
    u32 broadcasts[3 * VECTOR_INVARIANTS_MOST];
    u32 broadcast_count;
} Vector_Emit;

static void vector_loop_emit(Ir *ir, Vector_Loop *loop, Vector_Emit *emit, u32 header, u32 body, u32 entry, u32 first, u32 last, u32 copies, u32 exit) {
    u32 lanes = 16 / loop->lane_size;
    u32_array_push(ir->arena, &ir->block_predecessors[header], entry);
    u32_array_push(ir->arena, &ir->block_predecessors[header], body);
    u32_array_push(ir->arena, &ir->block_predecessors[body], header);
    u32 phi_list = list_add(ir, 2);
    u32 counter = block_emit(ir, header, IR_PHI, IR_64, IR_NO_VALUE, IR_NO_VALUE, phi_list, 0);
    u32 more = block_emit(ir, header, IR_NOT_EQUAL, IR_U8, counter, last, IR_NO_VALUE, 0);
    block_emit(ir, header, IR_BRANCH, IR_VOID, more, body, exit, 0);
    U32_Array *body_list = &ir->block_instructions[loop->body];
    for (u32 k = 0; k < body_list->count; k++) {
        u32 v = body_list->items[k];
        Ir_Op op = (Ir_Op)ir->ops[v];
        Ir_Type type = (Ir_Type)ir->types[v];
        Vector_Op operation;
        for (u32 copy = 0; copy < copies; copy++) {
            u32 *vectors = emit->vectors + (u64)copy * loop->kind_count;
            if (op == IR_LOAD || op == IR_STORE) {
                u32 i = access_of(loop, v);
                u32 base = access_start(ir, loop, emit->starts, i);
                u32 stored = operand(ir, ir->b[v]);
                u32 value = IR_NO_VALUE;
                if (op == IR_STORE) value = lane_vector(ir, loop, vectors, emit->broadcasts, &emit->broadcast_count, stored, (Ir_Type)ir->types[stored]);
                u8 scale = (u8)(ir->b2[v] & ~LOAD_VOLATILE);
                u32 access = block_emit(ir, body, op == IR_LOAD ? IR_VECTOR_LOAD : IR_VECTOR_STORE, op == IR_LOAD ? IR_V128 : IR_VOID, base, value, counter, scale);
                ir->constants[access] = loop->accesses[i].displacement + 16 * (i64)copy;
                if (op == IR_LOAD) vectors[v] = access;
            } else if (lane_kind(loop, v) == LANE_VECTOR && lane_vector_op(op, type, &operation)) {
                u32 x = lane_vector(ir, loop, vectors, emit->broadcasts, &emit->broadcast_count, operand(ir, ir->a[v]), type);
                u32 y = lane_vector(ir, loop, vectors, emit->broadcasts, &emit->broadcast_count, operand(ir, ir->b[v]), type);
                vectors[v] = block_emit(ir, body, IR_VECTOR_VALUE, IR_V128, x, y, type, (u8)operation);
            }
        }
    }
    u32 step_size = constant_append(ir, IR_64, lanes * copies);
    u32 step = block_emit(ir, body, IR_ADD, IR_64, counter, step_size, IR_NO_VALUE, 0);
    block_emit(ir, body, IR_JUMP, IR_VOID, header, IR_NO_VALUE, IR_NO_VALUE, 0);
    ir->extra.items[phi_list + 1] = first;
    ir->extra.items[phi_list + 2] = step;
}

// Whether the vectors of a pair, distance bytes apart, keep the order of the
// scalar loop when a turn holds width bytes of each: the same element, or
// width bytes apart at least, so the bytes of one turn never meet.
static u32 distance_apart(Ir *ir, u32 preheader, u32 distance, i64 width) {
    u32 zero = constant_append(ir, IR_64, 0);
    u32 below = constant_append(ir, IR_64, width - 1);
    u32 shifted = preheader_value(ir, preheader, IR_ADD, IR_64, distance, below, IR_NO_VALUE, 0);
    u32 span = constant_append(ir, IR_64, 2 * width - 2);
    u32 far = preheader_value(ir, preheader, IR_GREATER, IR_U8, shifted, span, IR_NO_VALUE, 0);
    u32 same = preheader_value(ir, preheader, IR_EQUAL, IR_U8, distance, zero, IR_NO_VALUE, 0);
    return preheader_value(ir, preheader, IR_OR, IR_U8, far, same, IR_NO_VALUE, 0);
}

// The preheader computes the count of turns and the counters where the
// unrolled vector turns, then the single vector turns, end; the scalar
// header takes the counter from there.
static void loop_rewrite(Ir *ir, Vector_Loop *loop, u32 *pairs, u32 pair_count, Arena *scratch) {
    u32 lanes = 16 / loop->lane_size;
    u32 copies = loop->copies;
    u32 preheader = loop->preheader;
    // The count of turns, 0 when the loop runs none: the comparison of the
    // header, then the difference, exact in 64 bits when it holds.
    u32 zero = constant_append(ir, IR_64, 0);
    u32 runs = preheader_value(ir, preheader, IR_LESS, IR_U8, loop->start, loop->limit, IR_NO_VALUE, loop->limit_signed);
    u32 difference = preheader_value(ir, preheader, IR_SUBTRACT, IR_64, loop->limit, loop->start, IR_NO_VALUE, 0);
    u32 count = preheader_value(ir, preheader, IR_SELECT, IR_64, runs, difference, zero, 0);
    // Each bounds check holds in the vector turns: the count stops at the
    // length, unsigned, so the scalar loop traps where it would.
    for (u32 i = 0; i < loop->length_count; i++) {
        u32 length = loop->lengths[i];
        u32 inside = preheader_value(ir, preheader, IR_LESS, IR_U8, loop->start, length, IR_NO_VALUE, 0);
        u32 room = preheader_value(ir, preheader, IR_SUBTRACT, IR_64, length, loop->start, IR_NO_VALUE, 0);
        u32 room_held = preheader_value(ir, preheader, IR_SELECT, IR_64, inside, room, zero, 0);
        u32 shorter = preheader_value(ir, preheader, IR_LESS, IR_U8, room_held, count, IR_NO_VALUE, 0);
        count = preheader_value(ir, preheader, IR_SELECT, IR_64, shorter, room_held, count, 0);
    }
    // The distance of each pair: the single vector turns run when the two
    // are at the same address or 16 bytes apart at least, the unrolled ones
    // when they are 16 bytes times the copies apart.
    Vector_Emit emit;
    u32 starts[VECTOR_ACCESSES_MOST];
    for (u32 i = 0; i < loop->access_count; i++) starts[i] = IR_NO_VALUE;
    emit.starts = starts;
    emit.broadcast_count = 0;
    u32 wide_count = count;
    for (u32 p = 0; p < pair_count; p++) {
        u32 s = pairs[2 * p];
        u32 x = pairs[2 * p + 1];
        u32 s_start = access_start(ir, loop, starts, s);
        u32 x_start = access_start(ir, loop, starts, x);
        u32 distance = preheader_value(ir, preheader, IR_SUBTRACT, IR_64, s_start, x_start, IR_NO_VALUE, 0);
        i64 apart_constant = loop->accesses[s].displacement - loop->accesses[x].displacement;
        if (apart_constant != 0) {
            u32 displacement = constant_append(ir, IR_64, apart_constant);
            distance = preheader_value(ir, preheader, IR_ADD, IR_64, distance, displacement, IR_NO_VALUE, 0);
        }
        u32 apart = distance_apart(ir, preheader, distance, 16);
        count = preheader_value(ir, preheader, IR_SELECT, IR_64, apart, count, zero, 0);
        if (copies > 1) {
            u32 wide_apart = distance_apart(ir, preheader, distance, 16 * (i64)copies);
            wide_count = preheader_value(ir, preheader, IR_SELECT, IR_64, wide_apart, wide_count, zero, 0);
        }
    }
    // A wide distance holds the narrow one, so the unrolled turns end
    // before the single ones.
    u32 mask = constant_append(ir, IR_64, -(i64)lanes);
    u32 vector_count = preheader_value(ir, preheader, IR_AND, IR_64, count, mask, IR_NO_VALUE, 0);
    u32 end = preheader_value(ir, preheader, IR_ADD, IR_64, loop->start, vector_count, IR_NO_VALUE, 0);
    u32 wide_end = loop->start;
    if (copies > 1) {
        u32 wide_mask = constant_append(ir, IR_64, -(i64)(lanes * copies));
        u32 wide_vectors = preheader_value(ir, preheader, IR_AND, IR_64, wide_count, wide_mask, IR_NO_VALUE, 0);
        wide_end = preheader_value(ir, preheader, IR_ADD, IR_64, loop->start, wide_vectors, IR_NO_VALUE, 0);
    }

    emit.vectors = ARENA_PUSH_ARRAY(scratch, u32, (u64)loop->kind_count * copies + 1);
    u32 jump = terminator(ir, preheader);
    u32 entry = preheader;
    u32 vector_header = IR_NO_VALUE;
    if (copies > 1) {
        u32 wide_header = block_add(ir);
        u32 wide_body = block_add(ir);
        vector_header = block_add(ir);
        ir->a[jump] = wide_header;
        vector_loop_emit(ir, loop, &emit, wide_header, wide_body, preheader, loop->start, wide_end, copies, vector_header);
        entry = wide_header;
    } else {
        vector_header = block_add(ir);
        ir->a[jump] = vector_header;
    }
    u32 vector_body = block_add(ir);
    vector_loop_emit(ir, loop, &emit, vector_header, vector_body, entry, wide_end, end, 1, loop->header);

    // The scalar loop comes from the single vector header, at the end of the vector turns.
    U32_Array *predecessors = &ir->block_predecessors[loop->header];
    u32 index = predecessors->items[0] == preheader ? 0 : 1;
    predecessors->items[index] = vector_header;
    ir->extra.items[ir->c[loop->counter] + 1 + index] = end;
}

void loops_vectorize(Ir *ir) {
    Temp scratch = scratch_begin(&ir->arena, 1);
    u32 blocks = ir->block_count;
    Vector_Loop loop;
    loop.kind_count = ir->count;
    loop.kinds = ARENA_PUSH_ARRAY(scratch.arena, u8, loop.kind_count + 1);
    for (u32 header = 0; header < blocks; header++) {
        u32 pairs[2 * VECTOR_CHECKS_MOST];
        u32 pair_count = 0;
        bool matched = loop_match(ir, header, &loop) && checks_plan(&loop, pairs, &pair_count);
        if (matched) {
            loop_rewrite(ir, &loop, pairs, pair_count, scratch.arena);
            // The rewrite added values: the kinds start again, all empty.
            loop.kind_count = ir->count;
            loop.kinds = ARENA_PUSH_ARRAY(scratch.arena, u8, loop.kind_count + 1);
        } else {
            // The kinds that the match set: the values of the header and of its body.
            U32_Array *list = &ir->block_instructions[header];
            for (u32 k = 0; k < list->count; k++) {
                if (list->items[k] < loop.kind_count) loop.kinds[list->items[k]] = LANE_NONE;
            }
            u32 last = terminator(ir, header);
            if (last != IR_NO_VALUE && ir->ops[last] == IR_BRANCH && ir->b[last] < ir->block_count) {
                U32_Array *body_list = &ir->block_instructions[ir->b[last]];
                for (u32 k = 0; k < body_list->count; k++) {
                    if (body_list->items[k] < loop.kind_count) loop.kinds[body_list->items[k]] = LANE_NONE;
                }
            }
        }
    }
    scratch_end(scratch);
}
