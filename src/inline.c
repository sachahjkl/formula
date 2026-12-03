// The inlining of the release mode: a direct call of a small procedure
// becomes a copy of its blocks in the caller
// (src/md/infrastructure/compiler_architecture.md, "The optimisations").
#include "ir.h"

#define INLINE_SIZE_MOST 64
// Call-free (leaf) procedures inline up to this size so hot helpers (like
// hash table lookups) can expose their struct fields to scalar replacement.
#define INLINE_LEAF_SIZE_MOST 72
// The rounds of calls in copies, and the values that inlining may add to a
// procedure past 4 times its own count.
#define INLINE_DEPTH_MOST 3
#define INLINE_GROWTH_MOST 1024
#define INLINE_FORCE_GROWTH_MOST 8192
// A procedure called once in the program goes into its caller up to this
// size: its own code then goes unused.
#define INLINE_ONCE_SIZE_MOST 160

static u32 instruction_count(Ir *ir) {
    u32 result = 0;
    for (u32 b = 0; b < ir->block_count; b++) {
        U32_Array *list = &ir->block_instructions[b];
        for (u32 k = 0; k < list->count; k++) {
            if (ir->ops[list->items[k]] != IR_SLOT_END) result++;
        }
    }
    return result;
}

// Whether the callee can go into a caller: small (or call-free leaf / #force_inline
// / single call site), not #force_no_inline, and with no change of the context,
// whose register the caller does not keep.
static bool inlinable(Ir *callee, bool once, bool force_inline, bool force_no_inline) {
    bool is_leaf = true;
    bool has_context = false;
    for (u32 b = 0; b < callee->block_count && !has_context; b++) {
        U32_Array *list = &callee->block_instructions[b];
        for (u32 k = 0; k < list->count && !has_context; k++) {
            Ir_Op op = (Ir_Op)callee->ops[list->items[k]];
            if (op == IR_SET_CONTEXT) has_context = true;
            if (op == IR_CALL || op == IR_CALL_INDIRECT || op == IR_SYSCALL) is_leaf = false;
        }
    }
    u32 limit = (once || force_inline) ? INLINE_ONCE_SIZE_MOST : is_leaf ? INLINE_LEAF_SIZE_MOST : INLINE_SIZE_MOST;
    bool result = !force_no_inline && !has_context && instruction_count(callee) <= limit;
    return result;
}

// The copy of the callee at the call, which is the instruction at the place
// in the block.
static void inline_at(Ir *ir, Ir *callee, u32 call, u32 block, u32 place, Arena *scratch) {
    u32 arguments = ir->c[call];
    // The block after the call: the instructions after it.
    u32 after = ir_block_add(ir);
    U32_Array *list = &ir->block_instructions[block];
    for (u32 k = place + 1; k < list->count; k++) {
        u32_array_push(ir->arena, &ir->block_instructions[after], list->items[k]);
        ir->blocks[list->items[k]] = after;
    }
    list = &ir->block_instructions[block];
    list->count = place;
    // The successors of the block now come from the block after.
    u32 successors[2];
    u32 successor_count = ir_successors(ir, after, successors);
    for (u32 i = 0; i < successor_count; i++) {
        U32_Array *predecessors = &ir->block_predecessors[successors[i]];
        for (u32 p = 0; p < predecessors->count; p++) {
            if (predecessors->items[p] == block) predecessors->items[p] = after;
        }
    }
    // The values and the blocks of the callee, then their fields.
    u32 *values = ARENA_PUSH_ARRAY(scratch, u32, callee->count + 1);
    u32 *blocks = ARENA_PUSH_ARRAY(scratch, u32, callee->block_count + 1);
    for (u32 b = 0; b < callee->block_count; b++) blocks[b] = ir_block_add(ir);
    ir_values_grow(ir, callee->count + 1);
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
        const Ir_Op_Info *info = &ir_op_info[callee->ops[v]];
        if (info->a == IR_FIELD_VALUE && callee->a[v] != IR_NO_VALUE) ir->a[n] = values[callee->a[v]];
        else if (info->a == IR_FIELD_BLOCK) ir->a[n] = blocks[callee->a[v]];
        if (info->b == IR_FIELD_VALUE && callee->b[v] != IR_NO_VALUE) ir->b[n] = values[callee->b[v]];
        else if (info->b == IR_FIELD_BLOCK) ir->b[n] = blocks[callee->b[v]];
        if (info->c == IR_FIELD_VALUE && callee->c[v] != IR_NO_VALUE) ir->c[n] = values[callee->c[v]];
        else if (info->c == IR_FIELD_BLOCK) ir->c[n] = blocks[callee->c[v]];
        else if (info->c == IR_FIELD_LIST && callee->c[v] != IR_NO_VALUE) {
            u32 from = callee->c[v];
            u32 count = callee->extra.items[from];
            u32 to = ir_list_add(ir, count);
            for (u32 i = 0; i < count; i++) ir->extra.items[to + 1 + i] = values[callee->extra.items[from + 1 + i]];
            ir->c[n] = to;
        } else if (callee->ops[v] == IR_BOUNDS && callee->c[v] != IR_NO_VALUE) {
            u32 from = callee->c[v];
            u32 count = callee->extra.items[from];
            u32 to = ir_list_add(ir, count);
            for (u32 i = 0; i < count; i++) ir->extra.items[to + 1 + i] = callee->extra.items[from + 1 + i];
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
    u32 jump = ir_value_new(ir, IR_JUMP, IR_VOID, block);
    ir->a[jump] = blocks[0];
    u32_array_push(ir->arena, &ir->block_instructions[block], jump);
    u32_array_push(ir->arena, &ir->block_predecessors[blocks[0]], block);
    // The results: the one value of the one return, or a phi of the returns.
    u32 results[4] = {IR_NO_VALUE, IR_NO_VALUE, IR_NO_VALUE, IR_NO_VALUE};
    for (u32 i = 0; i < result_count && i < 4; i++) {
        if (returns == 1) {
            results[i] = ir->extra.items[return_lists[0] + 1 + i];
        } else if (returns > 1) {
            u32 phi = ir_value_new(ir, IR_PHI, IR_VOID, after);
            u32 phi_list = ir_list_add(ir, returns);
            for (u32 r = 0; r < returns; r++) ir->extra.items[phi_list + 1 + r] = ir->extra.items[return_lists[r] + 1 + i];
            ir->types[phi] = ir->types[ir->extra.items[phi_list + 1]];
            ir->c[phi] = phi_list;
            ir_insert_before(ir, after, 0, phi);
            results[i] = phi;
        }
    }
    // End lifetimes of all stack slots created inside the inlined callee so
    // sequential calls to the same inlined helper reuse stack frame space.
    if (returns > 0) {
        u32 insert_at = 0;
        U32_Array *after_list = &ir->block_instructions[after];
        while (insert_at < after_list->count && ir->ops[after_list->items[insert_at]] == IR_PHI) insert_at++;
        for (u32 v = 0; v < callee->count; v++) {
            if (callee->ops[v] == IR_SLOT) {
                u32 end_v = ir_value_new(ir, IR_SLOT_END, IR_VOID, after);
                ir->a[end_v] = values[v];
                ir_insert_before(ir, after, insert_at++, end_v);
            }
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

static bool inline_calls_run(Ir *ir, Program *program, u32 procedure, Arena *arena, Data_Piece *piece) {
    bool has_call = false;
    for (u32 v = 0; v < ir->count; v++) {
        if (ir->ops[v] == IR_CALL) {
            has_call = true;
            break;
        }
    }
    if (!has_call) return false;
    Temp scratch = scratch_begin(&arena, 1);
    // Rounds by depth: the first takes the calls of the caller as lowered, each
    // next one the calls in the copies of the round before, in the order of
    // their values. The depth and the growth bound a recursion.
    bool inlined_any = false;
    u32 start = 0;
    u32 end = ir->count;
    u32 growth_most = INLINE_GROWTH_MOST + 4 * ir->count;
    u32 first_count = ir->count;
    for (u32 depth = 0; depth < INLINE_DEPTH_MOST && start < end; depth++) {
        bool round_inlined = false;
        for (u32 call = start; call < end; call++) {
            if (ir->ops[call] != IR_CALL) continue;
            u32 callee_procedure = ir->a[call];
            // An instance of a polymorphic procedure cannot be lowered on a worker
            // thread because snapshot loading mutates shared node facts; use the
            // immutable IR pre-lowered in call_counts_compute when available.
            if (callee_procedure == procedure || program->procedure_imports[callee_procedure] || procedure_is_asm(program, callee_procedure)) continue;
            u32 callee_entity = program->procedure_entities[callee_procedure];
            u32 callee_flags = callee_entity != 0 ? program->entities.flags[callee_entity] : 0;
            bool force_no_inline = (callee_flags & ENTITY_FORCE_NO_INLINE) != 0;
            bool force_inline = (callee_flags & ENTITY_FORCE_INLINE) != 0;
            u32 cap = force_inline ? INLINE_FORCE_GROWTH_MOST : growth_most;
            if (force_no_inline || ir->count - first_count > cap) continue;
            Ir *callee = NULL;
            if (program->procedure_snapshots[callee_procedure] != NULL) {
                if (program->procedure_inlines != NULL) callee = (Ir *)program->procedure_inlines[callee_procedure];
                if (callee == NULL) continue;
            } else {
                callee = ARENA_PUSH_ARRAY(scratch.arena, Ir, 1);
                lower(scratch.arena, program, callee_procedure, callee, piece);
                optimize(callee);
                bool once = program->procedure_call_counts != NULL && program->procedure_call_counts[callee_procedure] == 1;
                if (!inlinable(callee, once, force_inline, force_no_inline)) continue;
            }
            // The place of the call in its block.
            u32 block = ir->blocks[call];
            U32_Array *list = &ir->block_instructions[block];
            u32 place = list->count;
            for (u32 k = 0; k < list->count; k++) {
                if (list->items[k] == call) place = k;
            }
            if (place < list->count) {
                inline_at(ir, callee, call, block, place, scratch.arena);
                round_inlined = true;
                inlined_any = true;
            }
        }
        // The arguments of a call in a copy can name a result that the round replaced.
        if (round_inlined) ir_resolve_operands(ir);
        start = end;
        end = ir->count;
    }
    scratch_end(scratch);
    return inlined_any;
}

void inline_calls(Ir *ir, Program *program, u32 procedure, Arena *arena, Data_Piece *piece) {
    inline_calls_run(ir, program, procedure, arena, piece);
}

void call_counts_compute(Program *program, Arena *arena) {
    u32 *counts = ARENA_PUSH_ARRAY(arena, u32, program->procedure_count + 1);
    U32_Array *calls = &program->context_calls;
    for (u32 i = 0; i + 2 < calls->count; i += 3) {
        u32 callee = calls->items[i + 1];
        if (callee < program->procedure_count) counts[callee]++;
    }
    program->procedure_call_counts = counts;
    // Pre-lower inlinable polymorphic instances sequentially on the main thread
    // so parallel workers can inline them without touching shared snapshots.
    void **inlines = ARENA_PUSH_ARRAY(arena, void *, program->procedure_count + 1);
    Arena piece_bytes;
    Arena piece_lists;
    bool have_pieces = arena_create(&piece_bytes, (u64)1 << 24) && arena_create(&piece_lists, (u64)1 << 22);
    Arena *conflicts[1] = {arena};
    for (u32 p = 0; p < program->procedure_count && have_pieces; p++) {
        if (program->procedure_snapshots[p] == NULL || program->procedure_imports[p] || procedure_is_asm(program, p)) continue;
        u32 entity = program->procedure_entities[p];
        u32 flags = entity != 0 ? program->entities.flags[entity] : 0;
        bool force_no_inline = (flags & ENTITY_FORCE_NO_INLINE) != 0;
        bool force_inline = (flags & ENTITY_FORCE_INLINE) != 0;
        if (force_no_inline) continue;
        arena_reset(&piece_bytes);
        arena_reset(&piece_lists);
        Temp scratch = scratch_begin(conflicts, 1);
        Data_Piece piece = {0};
        piece.bytes = &piece_bytes;
        piece.start = 0;
        piece.lists = &piece_lists;
        Ir *trial = ARENA_PUSH_ARRAY(scratch.arena, Ir, 1);
        lower(scratch.arena, program, p, trial, &piece);
        bool clean = piece.error_count == 0 && piece_bytes.used == 0;
        if (clean) {
            optimize(trial);
            bool once = counts[p] == 1;
            if (inlinable(trial, once, force_inline, force_no_inline)) {
                arena_reset(&piece_bytes);
                arena_reset(&piece_lists);
                Data_Piece saved_piece = {0};
                saved_piece.bytes = &piece_bytes;
                saved_piece.start = 0;
                saved_piece.lists = &piece_lists;
                Ir *saved = ARENA_PUSH_ARRAY(arena, Ir, 1);
                lower(arena, program, p, saved, &saved_piece);
                optimize(saved);
                inlines[p] = saved;
            }
        }
        scratch_end(scratch);
    }
    if (have_pieces) {
        arena_destroy(&piece_bytes);
        arena_destroy(&piece_lists);
    }
    program->procedure_inlines = inlines;
}

void optimize_release(Ir *ir, Program *program, u32 procedure, Arena *arena, Data_Piece *piece) {
    optimize_before_inlining(ir);
    bool inlined_any = inline_calls_run(ir, program, procedure, arena, piece);
    if (inlined_any || ir->block_count > 1) optimize(ir);
    bool has_call = false;
    for (u32 v = 0; v < ir->count; v++) {
        if (ir->ops[v] == IR_CALL) {
            has_call = true;
            break;
        }
    }
    if (has_call && tail_calls_eliminate(ir, procedure)) optimize(ir);
    // Scan IR opcodes/types once so guaranteed no-op passes are skipped in O(1).
    bool has_load = false;
    bool has_mem = false;
    bool has_bounds = false;
    bool has_branch = false;
    bool has_shift = false;
    bool has_range_target = false;
    bool has_f64 = false;
    for (u32 v = 0; v < ir->count; v++) {
        Ir_Op op = (Ir_Op)ir->ops[v];
        if (op == IR_LOAD || op == IR_VECTOR_LOAD) {
            has_load = true;
            has_mem = true;
        } else if (op == IR_STORE || op == IR_VECTOR_STORE || op == IR_COPY) {
            has_mem = true;
        } else if (op == IR_BOUNDS) {
            has_bounds = true;
            has_range_target = true;
        } else if (op == IR_BRANCH) {
            has_branch = true;
        } else if (op == IR_SHIFT_LEFT || op == IR_SHIFT_RIGHT) {
            has_shift = true;
            has_range_target = true;
        } else if (op == IR_CONVERT && ir->types[v] == IR_64) {
            has_range_target = true;
        }
        if (ir->types[v] == IR_F64) has_f64 = true;
    }
    // Compute dominators, natural loops, and pure parameter loads once and
    // share them across the CFG-preserving passes.
    Temp scratch = scratch_begin(&arena, 1);
    Ir_Cfg cfg;
    bool have_cfg = ir->block_count > 0 && ir->block_count <= IR_CFG_BLOCKS_MOST;
    if (have_cfg) {
        ir_cfg_compute(ir, scratch.arena, &cfg);
        if (has_range_target) ranges_analyze_with(ir, &cfg);
    }
    u8 *pure_loads = (have_cfg && has_load) ? pure_loads_find(ir, program, scratch.arena) : NULL;
    bool gvn_changed = values_number_with(ir, program, have_cfg ? &cfg : NULL, pure_loads);
    bool no_simd = program->source.options != NULL && program->source.options->no_simd;
    if (has_shift) rotations_fold(ir);
    if (has_mem) addresses_fold(ir, no_simd);
    if (has_load) loads_forward_with(ir, program, have_cfg ? &cfg : NULL);
    if (have_cfg && cfg.loop_count > 0) {
        invariants_hoist_with(ir, program, &cfg, pure_loads);
        ivs_strength_reduce_with(ir, &cfg);
    }
    scratch_end(scratch);
    bool multi = ir->block_count > 1;
    if (multi || gvn_changed || has_mem || has_bounds || has_branch || has_shift || has_range_target) optimize_fold(ir);
    if (!no_simd) {
        if (multi) loops_vectorize(ir);
        if (has_f64) values_pair(ir);
    }
    if (ir->block_count > 1) {
        phi_blocks_collapse(ir);
        constants_hoist(ir);
        compares_sink(ir);
    }
    if (ir->block_count > 1 || gvn_changed || has_mem || has_bounds || has_branch || has_shift || has_range_target || has_f64) {
        dead_values_remove(ir);
    }
}
