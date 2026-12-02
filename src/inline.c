// The inlining of the release mode: a direct call of a small procedure
// becomes a copy of its blocks in the caller
// (src/md/infrastructure/compiler_architecture.md, "The optimisations").
#include "ir.h"

#define INLINE_SIZE_MOST 24
// The rounds of calls in copies, and the values that inlining may add to a
// procedure past 4 times its own count.
#define INLINE_DEPTH_MOST 3
#define INLINE_GROWTH_MOST 1024
// A procedure called once in the program goes into its caller up to this
// size: its own code then goes unused.
#define INLINE_ONCE_SIZE_MOST 160

static void values_room(Ir *ir, u32 count) {
    if (ir->count + count > ir->capacity) {
        u32 capacity = ir->capacity == 0 ? 64 : ir->capacity;
        while (capacity < ir->count + count) capacity *= 2;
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
}

static u32 block_add(Ir *ir) {
    if (ir->block_count == ir->block_capacity) {
        u32 capacity = ir->block_capacity == 0 ? 16 : ir->block_capacity * 2;
        U32_Array *instructions = ARENA_PUSH_ARRAY_UNINITIALIZED(ir->arena, U32_Array, capacity);
        U32_Array *predecessors = ARENA_PUSH_ARRAY_UNINITIALIZED(ir->arena, U32_Array, capacity);
        memcpy(instructions, ir->block_instructions, sizeof(U32_Array) * ir->block_count);
        memcpy(predecessors, ir->block_predecessors, sizeof(U32_Array) * ir->block_count);
        ir->block_instructions = instructions;
        ir->block_predecessors = predecessors;
        ir->block_capacity = capacity;
    }
    u32 result = ir->block_count++;
    ir->block_instructions[result] = (U32_Array){0};
    ir->block_predecessors[result] = (U32_Array){0};
    return result;
}

static u32 list_add(Ir *ir, u32 count) {
    u32 result = ir->extra.count;
    u32_array_push(ir->arena, &ir->extra, count);
    for (u32 i = 0; i < count; i++) u32_array_push(ir->arena, &ir->extra, IR_NO_VALUE);
    return result;
}

// Which fields of an instruction are values, blocks or lists.
static bool a_is_value(Ir_Op op) {
    return op != IR_NOP && op != IR_CONSTANT && op != IR_PARAMETER && op != IR_SLOT && op != IR_DATA && op != IR_PROCEDURE &&
           op != IR_CALL && op != IR_JUMP && op != IR_HOST;
}

static bool b_is_value(Ir_Op op) {
    return op != IR_NOP && op != IR_CONSTANT && op != IR_PARAMETER && op != IR_SLOT && op != IR_DATA && op != IR_PROCEDURE &&
           op != IR_BRANCH && op != IR_RESULT && op != IR_RETURN && op != IR_JUMP;
}

static bool c_is_list(Ir_Op op) {
    return op == IR_PHI || op == IR_CALL || op == IR_RETURN || op == IR_CALL_INDIRECT || op == IR_SYSCALL || op == IR_HOST;
}

static u32 instruction_count(Ir *ir) {
    u32 result = 0;
    for (u32 b = 0; b < ir->block_count; b++) result += ir->block_instructions[b].count;
    return result;
}

// Whether the callee can go into a caller: small, and with no change of the
// context, whose register the caller does not keep.
static bool inlinable(Ir *callee, bool once) {
    bool result = instruction_count(callee) <= (once ? INLINE_ONCE_SIZE_MOST : INLINE_SIZE_MOST);
    for (u32 b = 0; b < callee->block_count && result; b++) {
        U32_Array *list = &callee->block_instructions[b];
        for (u32 k = 0; k < list->count && result; k++) {
            if (callee->ops[list->items[k]] == IR_SET_CONTEXT) result = false;
        }
    }
    return result;
}

// The copy of the callee at the call, which is the instruction at the place
// in the block.
static void inline_at(Ir *ir, Ir *callee, u32 call, u32 block, u32 place, Arena *scratch) {
    u32 arguments = ir->c[call];
    // The block after the call: the instructions after it.
    u32 after = block_add(ir);
    U32_Array *list = &ir->block_instructions[block];
    for (u32 k = place + 1; k < list->count; k++) {
        u32_array_push(ir->arena, &ir->block_instructions[after], list->items[k]);
        ir->blocks[list->items[k]] = after;
    }
    list = &ir->block_instructions[block];
    list->count = place;
    // The successors of the block now come from the block after.
    U32_Array *moved = &ir->block_instructions[after];
    u32 last = moved->count > 0 ? moved->items[moved->count - 1] : IR_NO_VALUE;
    u32 successors[2] = {IR_NO_VALUE, IR_NO_VALUE};
    if (last != IR_NO_VALUE && ir->ops[last] == IR_JUMP) successors[0] = ir->a[last];
    if (last != IR_NO_VALUE && ir->ops[last] == IR_BRANCH) {
        successors[0] = ir->b[last];
        successors[1] = ir->c[last] != ir->b[last] ? ir->c[last] : IR_NO_VALUE;
    }
    for (u32 i = 0; i < 2; i++) {
        if (successors[i] == IR_NO_VALUE) continue;
        U32_Array *predecessors = &ir->block_predecessors[successors[i]];
        for (u32 p = 0; p < predecessors->count; p++) {
            if (predecessors->items[p] == block) predecessors->items[p] = after;
        }
    }
    // The values and the blocks of the callee, then their fields.
    u32 *values = ARENA_PUSH_ARRAY(scratch, u32, callee->count + 1);
    u32 *blocks = ARENA_PUSH_ARRAY(scratch, u32, callee->block_count + 1);
    for (u32 b = 0; b < callee->block_count; b++) blocks[b] = block_add(ir);
    values_room(ir, callee->count + 1);
    for (u32 v = 0; v < callee->count; v++) {
        if (callee->ops[v] == IR_PARAMETER) {
            values[v] = ir->extra.items[arguments + 1 + callee->a[v]];
        } else {
            u32 n = ir->count++;
            ir->ops[n] = callee->ops[v];
            ir->types[n] = callee->types[v];
            ir->b2[n] = callee->b2[v];
            ir->constants[n] = callee->constants[v];
            ir->a[n] = callee->a[v];
            ir->b[n] = callee->b[v];
            ir->c[n] = callee->c[v];
            ir->blocks[n] = callee->blocks[v] < callee->block_count ? blocks[callee->blocks[v]] : callee->blocks[v];
            ir->replacements[n] = IR_NO_VALUE;
            values[v] = n;
        }
    }
    u32 returns = 0;
    u32 result_count = 0;
    u32 *return_blocks = ARENA_PUSH_ARRAY(scratch, u32, callee->block_count + 1);
    u32 *return_lists = ARENA_PUSH_ARRAY(scratch, u32, callee->block_count + 1);
    for (u32 v = 0; v < callee->count; v++) {
        if (callee->ops[v] == IR_PARAMETER) continue;
        u32 n = values[v];
        Ir_Op op = (Ir_Op)callee->ops[v];
        if (a_is_value(op) && callee->a[v] != IR_NO_VALUE) ir->a[n] = values[callee->a[v]];
        if (op == IR_JUMP) ir->a[n] = blocks[callee->a[v]];
        if (b_is_value(op) && callee->b[v] != IR_NO_VALUE) ir->b[n] = values[callee->b[v]];
        if (op == IR_BRANCH) {
            ir->b[n] = blocks[callee->b[v]];
            ir->c[n] = blocks[callee->c[v]];
        }
        if ((op == IR_SELECT || op == IR_ATOMIC || op == IR_VECTOR || op == IR_MOVE || op == IR_X86) && callee->c[v] != IR_NO_VALUE) ir->c[n] = values[callee->c[v]];
        if (c_is_list(op) && callee->c[v] != IR_NO_VALUE) {
            u32 from = callee->c[v];
            u32 count = callee->extra.items[from];
            u32 to = list_add(ir, count);
            for (u32 i = 0; i < count; i++) ir->extra.items[to + 1 + i] = values[callee->extra.items[from + 1 + i]];
            ir->c[n] = to;
        }
    }
    // The blocks: their instructions, their predecessors; a return jumps to the block after.
    for (u32 b = 0; b < callee->block_count; b++) {
        u32 nb = blocks[b];
        U32_Array *from = &callee->block_instructions[b];
        for (u32 k = 0; k < from->count; k++) {
            u32 v = from->items[k];
            if (callee->ops[v] == IR_PARAMETER) continue;
            u32 n = values[v];
            if (callee->ops[v] == IR_RETURN) {
                return_blocks[returns] = nb;
                return_lists[returns] = ir->c[n];
                if (ir->extra.items[ir->c[n]] > result_count) result_count = ir->extra.items[ir->c[n]];
                returns++;
                ir->ops[n] = IR_JUMP;
                ir->a[n] = after;
                ir->b[n] = IR_NO_VALUE;
                ir->c[n] = IR_NO_VALUE;
                u32_array_push(ir->arena, &ir->block_predecessors[after], nb);
            }
            u32_array_push(ir->arena, &ir->block_instructions[nb], n);
        }
        U32_Array *predecessors = &callee->block_predecessors[b];
        for (u32 p = 0; p < predecessors->count; p++) u32_array_push(ir->arena, &ir->block_predecessors[nb], blocks[predecessors->items[p]]);
    }
    // The block of the call jumps to the entry of the copy.
    values_room(ir, 1);
    u32 jump = ir->count++;
    ir->ops[jump] = IR_JUMP;
    ir->types[jump] = IR_VOID;
    ir->b2[jump] = 0;
    ir->constants[jump] = 0;
    ir->a[jump] = blocks[0];
    ir->b[jump] = IR_NO_VALUE;
    ir->c[jump] = IR_NO_VALUE;
    ir->blocks[jump] = block;
    ir->replacements[jump] = IR_NO_VALUE;
    u32_array_push(ir->arena, &ir->block_instructions[block], jump);
    u32_array_push(ir->arena, &ir->block_predecessors[blocks[0]], block);
    // The results: the one value of the one return, or a phi of the returns.
    u32 results[4] = {IR_NO_VALUE, IR_NO_VALUE, IR_NO_VALUE, IR_NO_VALUE};
    for (u32 i = 0; i < result_count && i < 4; i++) {
        if (returns == 1) {
            results[i] = ir->extra.items[return_lists[0] + 1 + i];
        } else if (returns > 1) {
            values_room(ir, 1);
            u32 phi = ir->count++;
            u32 list = list_add(ir, returns);
            for (u32 r = 0; r < returns; r++) ir->extra.items[list + 1 + r] = ir->extra.items[return_lists[r] + 1 + i];
            ir->ops[phi] = IR_PHI;
            ir->types[phi] = ir->types[ir->extra.items[list + 1]];
            ir->b2[phi] = 0;
            ir->constants[phi] = 0;
            ir->a[phi] = IR_NO_VALUE;
            ir->b[phi] = IR_NO_VALUE;
            ir->c[phi] = list;
            ir->blocks[phi] = after;
            ir->replacements[phi] = IR_NO_VALUE;
            // The phis come first in their block.
            U32_Array *after_list = &ir->block_instructions[after];
            u32_array_push(ir->arena, after_list, phi);
            for (u32 k = after_list->count - 1; k > 0; k--) after_list->items[k] = after_list->items[k - 1];
            after_list->items[0] = phi;
            results[i] = phi;
        }
    }
    // The call and its results become the values of the copy.
    for (u32 v = 0; v < ir->count; v++) {
        if (ir->ops[v] == IR_RESULT && ir->a[v] == call && ir->b[v] < 4) {
            ir->ops[v] = IR_NOP;
            ir->replacements[v] = results[ir->b[v]];
        }
    }
    ir->ops[call] = IR_NOP;
    ir->replacements[call] = results[0];
}

void inline_calls(Ir *ir, Program *program, u32 procedure, Arena *arena, Data_Piece *piece) {
    Temp scratch = scratch_begin(&arena, 1);
    // Rounds by depth: the first takes the calls of the caller as lowered, each
    // next one the calls in the copies of the round before, in the order of
    // their values. The depth and the growth bound a recursion.
    u32 start = 0;
    u32 end = ir->count;
    u32 growth_most = INLINE_GROWTH_MOST + 4 * ir->count;
    u32 first_count = ir->count;
    for (u32 depth = 0; depth < INLINE_DEPTH_MOST && start < end; depth++) {
        for (u32 call = start; call < end; call++) {
            if (ir->ops[call] != IR_CALL || ir->count - first_count > growth_most) continue;
            u32 callee_procedure = ir->a[call];
            // An instance of a polymorphic procedure is not copied: its lowering
            // writes its snapshot into the facts of the nodes that all of its
            // instances share, which one thread does at a time.
            if (callee_procedure == procedure || program->procedure_imports[callee_procedure] || program->procedure_snapshots[callee_procedure] != NULL) continue;
            Ir *callee = ARENA_PUSH_ARRAY(scratch.arena, Ir, 1);
            lower(scratch.arena, program, callee_procedure, callee, piece);
            optimize(callee);
            bool once = program->procedure_call_counts != NULL && program->procedure_call_counts[callee_procedure] == 1;
            if (!inlinable(callee, once)) continue;
            // The place of the call in its block.
            u32 block = ir->blocks[call];
            U32_Array *list = &ir->block_instructions[block];
            u32 place = list->count;
            for (u32 k = 0; k < list->count; k++) {
                if (list->items[k] == call) place = k;
            }
            if (place < list->count) inline_at(ir, callee, call, block, place, scratch.arena);
        }
        // The arguments of a call in a copy can name a result that the round replaced.
        ir_resolve_operands(ir);
        start = end;
        end = ir->count;
    }
    scratch_end(scratch);
}

void call_counts_compute(Program *program, Arena *arena) {
    u32 *counts = ARENA_PUSH_ARRAY(arena, u32, program->procedure_count + 1);
    U32_Array *calls = &program->context_calls;
    for (u32 i = 0; i + 2 < calls->count; i += 3) {
        u32 callee = calls->items[i + 1];
        if (callee < program->procedure_count) counts[callee]++;
    }
    program->procedure_call_counts = counts;
}

void optimize_release(Ir *ir, Program *program, u32 procedure, Arena *arena, Data_Piece *piece) {
    optimize_before_inlining(ir);
    inline_calls(ir, program, procedure, arena, piece);
    optimize(ir);
    values_number(ir, program);
    rotations_fold(ir);
    addresses_fold(ir);
    loads_forward(ir, program);
    invariants_hoist(ir, program);
    loops_vectorize(ir);
    values_pair(ir);
    constants_hoist(ir);
    compares_sink(ir);
    dead_values_remove(ir);
}
