// x86-64 critical-edge splitting, block ordering, liveness, natural-loop
// holes, register coalescing, and linear-scan register allocation.
#include "x64_internal.h"

static u32 ctz32(u32 x) {
    u32 n = 0;
    if ((x & 0xFFFFu) == 0) { n += 16; x >>= 16; }
    if ((x & 0xFFu) == 0) { n += 8; x >>= 8; }
    if ((x & 0xFu) == 0) { n += 4; x >>= 4; }
    if ((x & 0x3u) == 0) { n += 2; x >>= 2; }
    if ((x & 1u) == 0) n += 1;
    return n;
}

static u32 ctz64(u64 x) {
    u32 lo = (u32)x;
    return lo != 0 ? ctz32(lo) : 32 + ctz32((u32)(x >> 32));
}

// An edge from a block with two successors to a block with phis gets a block
// of its own, where the moves of the phis go.
void x64_split_critical_edges(Generator *g) {
    Ir *ir = g->ir;
    u32 original = ir->block_count;
    if (original <= 1) {
        u32 term = original == 1 ? ir_terminator(ir, 0) : IR_NO_VALUE;
        if (term == IR_NO_VALUE || ir->ops[term] != IR_BRANCH) return;
    }
    for (u32 b = 0; b < original; b++) {
        u32 terminator = ir_terminator(ir, b);
        if (terminator == IR_NO_VALUE || ir->ops[terminator] != IR_BRANCH) continue;
        for (u32 side = 0; side < 2; side++) {
            u32 target = side == 0 ? ir->b[terminator] : ir->c[terminator];
            U32_Array *target_list = &ir->block_instructions[target];
            if (target_list->count == 0 || ir->ops[target_list->items[0]] != IR_PHI) continue;
            u32 edge = ir_block_add(ir);
            u32_array_push(g->arena, &ir->block_predecessors[edge], b);
            u32 jump = ir_value_new(ir, IR_JUMP, IR_VOID, edge);
            ir->a[jump] = target;
            u32_array_push(g->arena, &ir->block_instructions[edge], jump);
            // The edge takes the place of the block among the predecessors, so
            // the operands of the phis keep their order.
            U32_Array *predecessors = &ir->block_predecessors[target];
            for (u32 i = 0; i < predecessors->count; i++) {
                if (predecessors->items[i] == b) {
                    predecessors->items[i] = edge;
                    break;
                }
            }
            if (side == 0) ir->b[terminator] = edge;
            else ir->c[terminator] = edge;
        }
    }
}

void x64_order_blocks(Generator *g, const Ir_Cfg *cfg) {
    Ir *ir = g->ir;
    if (ir->block_count == 1) {
        g->order = ARENA_PUSH_ARRAY_UNINITIALIZED(g->arena, u32, 1);
        g->order[0] = 0;
        g->order_count = 1;
        return;
    }
    Temp scratch = scratch_begin(&g->arena, 1);
    u8 *visited = ARENA_PUSH_ARRAY(scratch.arena, u8, ir->block_count);
    u32 *stack = ARENA_PUSH_ARRAY_UNINITIALIZED(scratch.arena, u32, ir->block_count * 2 + 2);
    u32 *postorder = ARENA_PUSH_ARRAY_UNINITIALIZED(scratch.arena, u32, ir->block_count);
    u32 post_count = 0;
    u32 *innermost = NULL;
    if (g->release && cfg != NULL && cfg->loop_count > 0) {
        // Index of the smallest natural loop in cfg that holds each block.
        innermost = ARENA_PUSH_ARRAY(scratch.arena, u32, ir->block_count + 1);
        u32 *sizes = ARENA_PUSH_ARRAY(scratch.arena, u32, cfg->loop_count + 1);
        for (u32 b = 0; b < ir->block_count; b++) innermost[b] = IR_NO_VALUE;
        for (u32 l = 0; l < cfg->loop_count; l++) {
            u32 size = 0;
            for (u32 b = 0; b < ir->block_count; b++) {
                if (ir_cfg_in_loop(cfg, l, b)) size++;
            }
            sizes[l] = size;
            for (u32 b = 0; b < ir->block_count; b++) {
                if (!ir_cfg_in_loop(cfg, l, b)) continue;
                if (innermost[b] == IR_NO_VALUE || sizes[innermost[b]] > size) innermost[b] = l;
            }
        }
    }
    // An iterative depth-first walk: a block and the index of its next successor.
    stack[0] = 0;
    stack[1] = 0;
    u32 depth = 1;
    visited[0] = 1;
    while (depth > 0) {
        u32 block = stack[(depth - 1) * 2];
        u32 next = stack[(depth - 1) * 2 + 1];
        u32 targets[2];
        u32 count = ir_successors(ir, block, targets);
        if (next < count) {
            stack[(depth - 1) * 2 + 1] = next + 1;
            // The release mode visits the false side first, so the true side
            // (the body of a loop) comes right after its branch in the
            // order: a turn of a loop takes one jump, not two. A side that
            // leaves the innermost loop of the block goes first in any case,
            // so the blocks of the loop follow each other.
            u32 first = 1;
            bool decided = false;
            if (g->release && count == 2 && innermost != NULL && innermost[block] != IR_NO_VALUE) {
                bool inside_true = ir_cfg_in_loop(cfg, innermost[block], targets[0]);
                bool inside_false = ir_cfg_in_loop(cfg, innermost[block], targets[1]);
                if (inside_true != inside_false) {
                    first = inside_true ? 1 : 0;
                    decided = true;
                }
            }
            if (g->release && count == 2 && !decided) {
                u32 term = ir_terminator(ir, block);
                if (term != IR_NO_VALUE && ir->ops[term] == IR_BRANCH) {
                    u32 cond = ir->a[term];
                    if (cond < ir->count && ir->ops[cond] == IR_EQUAL &&
                        (ir->ops[ir->a[cond]] == IR_CONSTANT || ir->ops[ir->b[cond]] == IR_CONSTANT)) {
                        first = 0;
                    }
                }
            }
            u32 target = g->release && count == 2 ? targets[next == 0 ? first : 1 - first] : targets[next];
            if (!visited[target]) {
                visited[target] = 1;
                stack[depth * 2] = target;
                stack[depth * 2 + 1] = 0;
                depth++;
            }
        } else {
            postorder[post_count++] = block;
            depth--;
        }
    }
    g->order = ARENA_PUSH_ARRAY_UNINITIALIZED(g->arena, u32, post_count);
    for (u32 i = 0; i < post_count; i++) g->order[i] = postorder[post_count - 1 - i];
    g->order_count = post_count;
    scratch_end(scratch);
}

static void bit_set(u64 *bits, u32 index) {
    bits[index >> 6] |= (u64)1 << (index & 63);
}

static bool bit_get(const u64 *bits, u32 index) {
    return (bits[index >> 6] >> (index & 63)) & 1;
}

static u64 depth_weight(u32 depth) {
    u32 level = depth < 10 ? depth : 10;
    return (u64)1 << (3 * level);
}

static u64 *spill_weights(Generator *g, const u32 *depth, Arena *arena) {
    Ir *ir = g->ir;
    u32 n = ir->count;
    u64 *result = ARENA_PUSH_ARRAY(arena, u64, n + 1);
    for (u32 i = 0; i < g->order_count; i++) {
        u32 b = g->order[i];
        u64 weight = depth_weight(depth[b]);
        U32_Array *list = &ir->block_instructions[b];
        for (u32 k = 0; k < list->count; k++) {
            u32 v = list->items[k];
            result[v] += weight;
            if (ir->ops[v] != IR_PHI) X64_FOR_EACH_OPERAND(ir, v, operand, { result[operand] += weight; });
        }
        // The operands of the phis of the targets are read at the end of this block,
        // and each phi is written on its incoming edge if spilled.
        u32 targets[2];
        u32 count = ir_successors(ir, b, targets);
        for (u32 t = 0; t < count; t++) {
            U32_Array *predecessors = &ir->block_predecessors[targets[t]];
            u32 at = 0;
            while (at < predecessors->count && predecessors->items[at] != b) at++;
            U32_Array *phis = &ir->block_instructions[targets[t]];
            for (u32 k = 0; k < phis->count && ir->ops[phis->items[k]] == IR_PHI && at < predecessors->count; k++) {
                u32 phi = phis->items[k];
                u32 operand = ir->extra.items[ir->c[phi] + 1 + at];
                if (operand == phi) continue;
                if (x64_has_location(ir, operand)) result[operand] += weight;
                if (x64_has_location(ir, phi)) result[phi] += weight;
            }
        }
    }
    // Loop phis anchor multi-step update chains (e.g. ARX state words): weigh
    // each phi by the length of its in-loop update chain so single-use temps
    // cannot evict a loop-carried state register.
    for (u32 i = 0; i < g->order_count; i++) {
        u32 b = g->order[i];
        if (depth[b] == 0) continue;
        u64 weight = depth_weight(depth[b]);
        U32_Array *list = &ir->block_instructions[b];
        for (u32 k = 0; k < list->count && ir->ops[list->items[k]] == IR_PHI; k++) {
            u32 phi = list->items[k];
            u32 operands = ir->c[phi];
            u32 op_count = ir->extra.items[operands];
            u32 best_steps = 0;
            for (u32 o = 0; o < op_count; o++) {
                u32 cur = ir->extra.items[operands + 1 + o];
                u32 steps = 0;
                while (steps < 12 && cur < n && cur != phi && ir->ops[cur] != IR_PHI && depth[ir->blocks[cur]] >= depth[b]) {
                    Ir_Op cop = (Ir_Op)ir->ops[cur];
                    bool chain = cop == IR_ADD || cop == IR_SUBTRACT || cop == IR_AND || cop == IR_OR || cop == IR_XOR ||
                                 cop == IR_MULTIPLY || cop == IR_ROTATE || cop == IR_SHIFT_LEFT || cop == IR_SHIFT_RIGHT ||
                                 cop == IR_NEGATE || cop == IR_NOT || cop == IR_CONVERT;
                    if (!chain) break;
                    steps++;
                    cur = ir->a[cur];
                }
                if (cur == phi && steps > best_steps) best_steps = steps;
            }
            if (best_steps > 0) result[phi] += (u64)best_steps * weight;
        }
    }
    return result;
}

// The values that live across each call, exactly: the live set after the
// call, from the liveness of the blocks walked backward. Each one costs a
// store and a load at each call it crosses when it keeps a caller-saved
// register (costs), so the release mode splits its interval around the call
// instead of moving the whole of it to the frame.
static void calls_crossed(Generator *g, const u64 *live_out, u32 words, const u32 *depth, u64 *costs, Arena *scratch) {
    Ir *ir = g->ir;
    u32 n = ir->count;
    g->crossing_first = ARENA_PUSH_ARRAY(g->arena, u32, n + 1);
    g->crossing_count = ARENA_PUSH_ARRAY(g->arena, u32, n + 1);
    g->crossing = (U32_Array){0};
    u64 *live = ARENA_PUSH_ARRAY(scratch, u64, words + 1);
    for (u32 i = 0; i < g->order_count; i++) {
        u32 b = g->order[i];
        bool has_call = false;
        U32_Array *list = &ir->block_instructions[b];
        for (u32 k = 0; k < list->count && !has_call; k++) has_call = x64_is_call((Ir_Op)ir->ops[list->items[k]]);
        if (!has_call) continue;
        const u64 *out = live_out + (u64)words * b;
        for (u32 w = 0; w < words; w++) live[w] = out[w];
        u64 weight = 2 * depth_weight(depth[b]);
        for (u32 k = list->count; k > 0; k--) {
            u32 v = list->items[k - 1];
            live[v >> 6] &= ~((u64)1 << (v & 63));
            if (x64_is_call((Ir_Op)ir->ops[v])) {
                g->crossing_first[v] = g->crossing.count;
                for (u32 w = 0; w < words; w++) {
                    u64 bits = live[w];
                    for (u32 bit = 0; bit < 64 && bits != 0; bit++) {
                        if (!((bits >> bit) & 1)) continue;
                        u32 x = w * 64 + bit;
                        u32_array_push(g->arena, &g->crossing, x);
                        costs[x] += weight;
                    }
                }
                g->crossing_count[v] = g->crossing.count - g->crossing_first[v];
            }
            if (ir->ops[v] != IR_PHI) X64_FOR_EACH_OPERAND(ir, v, operand, { bit_set(live, operand); });
        }
    }
}

// For each value, a phi that reads it, or IR_NO_VALUE: the last one in the
// order of the blocks.
static u32 *phi_users_find(Generator *g, Arena *arena) {
    Ir *ir = g->ir;
    u32 *result = ARENA_PUSH_ARRAY(arena, u32, ir->count + 1);
    for (u32 v = 0; v < ir->count; v++) result[v] = IR_NO_VALUE;
    for (u32 i = 0; i < g->order_count; i++) {
        U32_Array *list = &ir->block_instructions[g->order[i]];
        for (u32 k = 0; k < list->count && ir->ops[list->items[k]] == IR_PHI; k++) {
            u32 phi = list->items[k];
            for (u32 o = 0; o < ir->extra.items[ir->c[phi]]; o++) {
                u32 operand = ir->extra.items[ir->c[phi] + 1 + o];
                if (x64_has_location(ir, operand)) result[operand] = phi;
            }
        }
    }
    return result;
}

// Whether the selection of the instruction may write rdx: the ones below
// never do, whatever the places of their operands (an index with no
// register goes to r11 in the release mode). A comparison that a select
// follows emits the select, which takes rdx as its scratch.
static bool rdx_writes_at(Ir *ir, u32 w, u32 next) {
    Ir_Op op = (Ir_Op)ir->ops[w];
    bool result = true;
    switch (op) {
    case IR_CONSTANT: case IR_PARAMETER: case IR_PHI: case IR_SLOT: case IR_DATA: case IR_PROCEDURE: case IR_CONTEXT:
    case IR_ADD: case IR_SUBTRACT: case IR_AND: case IR_OR: case IR_XOR:
    case IR_SHIFT_LEFT: case IR_SHIFT_RIGHT: case IR_ROTATE: case IR_NEGATE: case IR_NOT: case IR_CONVERT:
    case IR_LOAD: case IR_STORE: case IR_VECTOR_LOAD: case IR_VECTOR_STORE: case IR_VECTOR_VALUE: case IR_VECTOR_EXTRACT:
    case IR_VECTOR_INSERT: case IR_VECTOR_BROADCAST: case IR_VECTOR_PAIR: case IR_VECTOR_MASK:
    case IR_FLOAT_MIN: case IR_FLOAT_MAX: case IR_BYTE_SWAP: case IR_CLZ: case IR_CTZ: case IR_BITCAST:
    case IR_JUMP: case IR_BRANCH: case IR_BOUNDS: case IR_SQRT: case IR_SELECT:
    case IR_EQUAL: case IR_NOT_EQUAL: case IR_LESS: case IR_LESS_EQUAL: case IR_GREATER: case IR_GREATER_EQUAL:
        result = false;
        break;
    case IR_MULTIPLY:
        result = next != IR_NO_VALUE && ir->ops[next] == IR_MULTIPLY_HIGH;
        break;
    case IR_DIVIDE: case IR_REMAINDER:
        result = !ir_type_is_float((Ir_Type)ir->types[w]);
        break;
    default:
        break;
    }
    return result;
}

static bool is_indexed_load(Ir *ir, u32 x) {
    return x != IR_NO_VALUE && x < ir->count && ir->ops[x] == IR_LOAD && ir->c[x] != IR_NO_VALUE;
}

// Whether the selection of the instruction may write r11 in the release mode:
// only non-float ALU, non-indexed loads/stores, non-stack parameters, jumps,
// and bounds checks are guaranteed not to clobber r11.
static bool r11_writes_at(Ir *ir, u32 w) {
    Ir_Op op = (Ir_Op)ir->ops[w];
    bool result = true;
    switch (op) {
    case IR_CONSTANT: case IR_PHI: case IR_SLOT: case IR_DATA: case IR_PROCEDURE: case IR_CONTEXT:
    case IR_JUMP: case IR_BRANCH: case IR_BOUNDS:
        result = false;
        break;
    case IR_PARAMETER:
        result = ir->a[w] >= 6 || ir_type_is_float((Ir_Type)ir->types[w]);
        break;
    case IR_ADD: case IR_SUBTRACT: case IR_MULTIPLY: case IR_AND: case IR_OR: case IR_XOR:
        result = ir_type_is_float((Ir_Type)ir->types[w]) || ir->types[w] == IR_V128 ||
                 is_indexed_load(ir, ir->a[w]) || is_indexed_load(ir, ir->b[w]);
        break;
    case IR_SHIFT_LEFT: case IR_SHIFT_RIGHT: case IR_ROTATE: case IR_NEGATE: case IR_NOT:
    case IR_SELECT: case IR_DIVIDE: case IR_REMAINDER: case IR_MULTIPLY_HIGH:
        result = ir_type_is_float((Ir_Type)ir->types[w]) || ir->types[w] == IR_V128;
        break;
    case IR_EQUAL: case IR_NOT_EQUAL: case IR_LESS: case IR_LESS_EQUAL: case IR_GREATER: case IR_GREATER_EQUAL:
        result = ir_type_is_float((Ir_Type)ir->types[ir->a[w]]) || ir->types[ir->a[w]] == IR_V128 ||
                 is_indexed_load(ir, ir->a[w]) || is_indexed_load(ir, ir->b[w]);
        break;
    case IR_CONVERT:
    case IR_BITCAST:
        result = ir_type_is_float((Ir_Type)ir->types[w]) || ir_type_is_float((Ir_Type)ir->types[ir->a[w]]);
        break;
    case IR_LOAD: case IR_STORE:
        result = ir->c[w] != IR_NO_VALUE || ir_type_is_float((Ir_Type)(op == IR_LOAD ? ir->types[w] : ir->types[ir->b[w]]));
        break;
    case IR_VECTOR_LOAD: case IR_VECTOR_STORE:
        result = ir->c[w] != IR_NO_VALUE;
        break;
    case IR_VECTOR_VALUE: case IR_VECTOR_EXTRACT: case IR_VECTOR_INSERT: case IR_VECTOR_BROADCAST: case IR_VECTOR_PAIR:
    case IR_VECTOR_MASK: case IR_BYTE_SWAP: case IR_CLZ: case IR_CTZ:
        result = false;
        break;
    default:
        break;
    }
    return result;
}

// Whether a write in the sorted list conflicts with value v's live range
// [start, end], skipping writes in sibling blocks where v is neither live-in
// nor live-out.
static bool writes_conflict(const Ir *ir, const u32 *writes, const u32 *write_blocks, u32 count,
                            u32 v, u32 start, u32 end, const u64 *live_in, const u64 *live_out, u32 words) {
    u32 low = 0;
    u32 high = count;
    while (low < high) {
        u32 middle = low + (high - low) / 2;
        if (writes[middle] < start) low = middle + 1;
        else high = middle;
    }
    u32 v_block = ir->blocks[v];
    bool hit = false;
    for (u32 i = low; i < count && writes[i] <= end && !hit; i++) {
        u32 wb = write_blocks[i];
        if (wb == v_block || bit_get(live_in + (u64)words * wb, v) || bit_get(live_out + (u64)words * wb, v)) {
            hit = true;
        }
    }
    return hit;
}

// The register that saves a move when the value takes it, or NO_REGISTER.
static u8 register_hint(Generator *g, u32 v, const u32 *phi_users, const u8 *param_arrivals, u32 param_total) {
    Ir *ir = g->ir;
    Ir_Op op = (Ir_Op)ir->ops[v];
    u8 result = NO_REGISTER;
    u32 phi = phi_users != NULL ? phi_users[v] : IR_NO_VALUE;
    if (phi != IR_NO_VALUE && g->locations[phi].reg != NO_REGISTER) result = g->locations[phi].reg;
    if (result == NO_REGISTER && op == IR_PARAMETER && param_arrivals != NULL && ir->a[v] < param_total) {
        result = param_arrivals[ir->a[v]];
    }
    if (result == NO_REGISTER && op == IR_PHI) {
        for (u32 o = 0; o < ir->extra.items[ir->c[v]] && result == NO_REGISTER; o++) {
            u32 operand = ir->extra.items[ir->c[v] + 1 + o];
            if (operand < ir->count && x64_has_location(ir, operand) && g->locations[operand].reg != NO_REGISTER) {
                result = g->locations[operand].reg;
            }
        }
    }
    bool two_operand = op == IR_ADD || op == IR_SUBTRACT || op == IR_AND || op == IR_OR || op == IR_XOR || op == IR_MULTIPLY ||
                       op == IR_DIVIDE || op == IR_NEGATE || op == IR_NOT || op == IR_CONVERT || op == IR_SHIFT_LEFT || op == IR_SHIFT_RIGHT ||
                       op == IR_ROTATE || op == IR_FLOAT_MIN || op == IR_FLOAT_MAX || op == IR_BYTE_SWAP;
    if (result == NO_REGISTER && two_operand) {
        u32 a = ir->a[v];
        if (a != IR_NO_VALUE && a < ir->count && x64_has_location(ir, a) && g->interval_ends[a] <= g->positions[v]) result = g->locations[a].reg;
        if (result == NO_REGISTER && g->release && a != IR_NO_VALUE && a < ir->count && x64_has_location(ir, a) &&
            (ir->ops[a] == IR_PHI || (op == IR_CONVERT && !ir_type_is_float((Ir_Type)ir->types[v]) && !ir_type_is_float((Ir_Type)ir->types[a])))) {
            result = g->locations[a].reg;
        }
        bool commutes = op == IR_ADD || op == IR_AND || op == IR_OR || op == IR_XOR || op == IR_MULTIPLY;
        if (result == NO_REGISTER && g->release && commutes) {
            u32 b = ir->b[v];
            if (b != IR_NO_VALUE && b < ir->count && x64_has_location(ir, b) && (g->interval_ends[b] <= g->positions[v] || ir->ops[b] == IR_PHI)) {
                result = g->locations[b].reg;
            }
        }
    }
    if (result == NO_REGISTER && op == IR_MULTIPLY_HIGH) result = RDX;
    return result;
}

// Whether a value can share the register of its holder: the value lives in
// one block, where the holder is dead from the start of the value to the end
// of the block, and the holder is not live out of it.
static bool register_shared(Generator *g, u32 v, u32 holder, u8 reg, const u64 *live_out, u32 words, const u64 *call_costs) {
    Ir *ir = g->ir;
    u32 b = ir->blocks[v];
    u32 start = g->interval_starts[v];
    bool unsaved_caller = reg == R10 || reg == R11 || reg == RDX;
    bool call_ok = call_costs == NULL || (call_costs[holder] == 0 && call_costs[v] == 0);
    bool v_no_call = call_costs == NULL || call_costs[v] == 0;
    bool result = b < ir->block_count && start >= g->block_starts[b] && g->interval_ends[v] <= g->block_ends[b] &&
                  (g->hole_firsts == NULL || g->hole_firsts[holder] == IR_NO_VALUE) && ir->ops[holder] != IR_PARAMETER &&
                  (!unsaved_caller || call_ok) && v_no_call &&
                  (live_out == NULL || !bit_get(live_out + (u64)words * b, holder)) && (ir->blocks[holder] != b || g->positions[holder] <= start);
    U32_Array *list = result ? &ir->block_instructions[b] : NULL;
    for (u32 k = 0; result && k < list->count; k++) {
        u32 w = list->items[k];
        if (ir->ops[w] == IR_PHI || g->positions[w] <= start) continue;
        X64_FOR_EACH_OPERAND(ir, w, operand, { if (operand == holder) result = false; });
    }
    return result;
}

// Whether x is live just after the definition of v, by the liveness of the blocks.
static bool live_after_definition(Generator *g, u32 x, u32 v, const u64 *live_in, const u64 *live_out, u32 words) {
    Ir *ir = g->ir;
    u32 b = ir->blocks[v];
    bool result = false;
    if (ir->ops[v] == IR_PHI) {
        result = (live_in != NULL && bit_get(live_in + (u64)words * b, x)) || (ir->ops[x] == IR_PHI && ir->blocks[x] == b && x != v);
    } else {
        U32_Array *list = &ir->block_instructions[b];
        bool after = false;
        bool redefined = false;
        for (u32 k = 0; k < list->count && !result && !redefined; k++) {
            u32 w = list->items[k];
            if (after) {
                bool skipped_carry = g->carry_fused != NULL && (g->carry_fused[w] == 1 || g->carry_fused[w] == 2 || g->carry_fused[w] == 4);
                if (!skipped_carry) X64_FOR_EACH_OPERAND(ir, w, operand, { if (operand == x) result = true; });
                if (w == x) redefined = true;
            }
            if (w == v) after = true;
        }
        if (!result && !redefined && live_out != NULL) result = bit_get(live_out + (u64)words * b, x);
    }
    return result;
}

static bool has_hole_covering(Generator *g, u32 holder, u32 start, u32 end) {
    if (g->hole_firsts == NULL) return false;
    bool covered = false;
    for (u32 h = g->hole_firsts[holder]; h != IR_NO_VALUE && !covered; h = g->holes.items[h + HOLE_NEXT]) {
        if (g->holes.items[h + HOLE_START] <= start && end <= g->holes.items[h + HOLE_END]) covered = true;
    }
    return covered;
}

// Whether two values may hold one register: neither is live at the
// definition of the other (in SSA, two live ranges meet only there).
static bool registers_coalesce(Generator *g, u32 v, u32 holder, u8 reg, const u64 *live_in, const u64 *live_out, u32 words, const u64 *call_costs) {
    Ir *ir = g->ir;
    // Unsaved scratch-like caller registers (r10, r11, rdx) cannot hold any
    // call-crossing value; rsi/rdi/r8/r9/xmm save each live value around calls
    // independently, so non-interfering values can share them safely.
    bool unsaved_caller = reg == R10 || reg == R11 || reg == RDX;
    bool call_ok = call_costs == NULL || (call_costs[holder] == 0 && call_costs[v] == 0);
    bool result = ir->blocks[v] < ir->block_count && ir->blocks[holder] < ir->block_count &&
                  (g->hole_firsts == NULL || g->hole_firsts[holder] == IR_NO_VALUE) &&
                  (!unsaved_caller || call_ok) && ir->ops[holder] != IR_PARAMETER;
    if (result) result = !live_after_definition(g, holder, v, live_in, live_out, words) && !live_after_definition(g, v, holder, live_in, live_out, words);
    return result;
}

static u32 next_emitted_index(Ir *ir, const U32_Array *list, u32 k) {
    u32 nk = k + 1;
    while (nk < list->count) {
        Ir_Op skip_op = (Ir_Op)ir->ops[list->items[nk]];
        if (skip_op == IR_NOP || skip_op == IR_CONSTANT || skip_op == IR_SLOT || skip_op == IR_SLOT_END || skip_op == IR_DATA || skip_op == IR_PROCEDURE) nk++;
        else break;
    }
    return nk;
}

static bool rcx_safe_operand(Generator *g, u32 op_val) {
    Ir *ir = g->ir;
    bool result = false;
    if (op_val < ir->count) {
        u8 r = x64_register_of(g, op_val);
        i32 imm;
        Ir_Op k = (Ir_Op)ir->ops[op_val];
        bool in_frame = r == NO_REGISTER && g->locations[op_val].offset != 0 &&
                        k != IR_CONSTANT && k != IR_SLOT && k != IR_DATA && k != IR_PROCEDURE;
        result = (r != NO_REGISTER && r != RCX) || x64_immediate_of(ir, op_val, &imm) || in_frame;
    }
    return result;
}

static bool slot_compatible(Generator *g, u32 v, u32 slot, const u32 *slot_head, const u32 *slot_next,
                            const u64 *live_in, const u64 *live_out, u32 words) {
    bool result = true;
    for (u32 u = slot_head[slot]; u != IR_NO_VALUE && result; u = slot_next[u]) {
        if (live_after_definition(g, v, u, live_in, live_out, words) ||
            live_after_definition(g, u, v, live_in, live_out, words)) {
            result = false;
        }
    }
    return result;
}

// The natural loops of the release mode from Ir_Cfg: for each header in
// block-order sequence, the span [header .. last member in g->order], the
// values read across that span (sound for contiguous hole positions), and
// the exits leaving the span.
typedef struct Loops {
    u32 count;
    u32 *starts;      // positions
    u32 *ends;
    u32 *preheaders;  // single outside block jumping to header, or NO_BLOCK
    u64 *reads;       // words bits for each loop
    u32 *exit_firsts; // into exits
    u32 *exit_counts;
    U32_Array exits;  // blocks
} Loops;

// The loops go to *out: a struct of more than 16 bytes is no return value.
static void loops_find(Generator *g, const Ir_Cfg *cfg, u32 words, Arena *arena, Loops *out) {
    Ir *ir = g->ir;
    Loops result = {0};
    u32 *index = ARENA_PUSH_ARRAY(arena, u32, ir->block_count + 1);
    u32 *header_loop = ARENA_PUSH_ARRAY(arena, u32, ir->block_count + 1);
    for (u32 b = 0; b < ir->block_count; b++) {
        index[b] = NO_BLOCK;
        header_loop[b] = IR_NO_VALUE;
    }
    for (u32 i = 0; i < g->order_count; i++) index[g->order[i]] = i;
    u32 count = 0;
    for (u32 l = 0; cfg != NULL && l < cfg->loop_count; l++) {
        u32 h = cfg->loop_headers[l];
        if (h < ir->block_count && index[h] != NO_BLOCK) {
            header_loop[h] = l;
            count++;
        }
    }
    if ((u64)count * words > LOOP_READS_MOST) count = 0;
    result.starts = ARENA_PUSH_ARRAY(arena, u32, count + 1);
    result.ends = ARENA_PUSH_ARRAY(arena, u32, count + 1);
    result.preheaders = ARENA_PUSH_ARRAY(arena, u32, count + 1);
    result.reads = ARENA_PUSH_ARRAY(arena, u64, (u64)count * words + 1);
    result.exit_firsts = ARENA_PUSH_ARRAY(arena, u32, count + 1);
    result.exit_counts = ARENA_PUSH_ARRAY(arena, u32, count + 1);
    for (u32 i = 0; i < g->order_count && count > 0; i++) {
        u32 l = header_loop[g->order[i]];
        if (l == IR_NO_VALUE) continue;
        u32 last_idx = i;
        for (u32 j = i; j < g->order_count; j++) {
            if (ir_cfg_in_loop(cfg, l, g->order[j])) last_idx = j;
        }
        u32 k = result.count++;
        result.starts[k] = g->block_starts[g->order[i]];
        result.ends[k] = g->block_ends[g->order[last_idx]];
        u32 preheader = NO_BLOCK;
        if (cfg->loop_outside_count[l] == 1) {
            u32 outside = cfg->loop_outside[l];
            u32 term = ir_terminator(ir, outside);
            if (term != IR_NO_VALUE && ir->ops[term] == IR_JUMP && ir->a[term] == g->order[i]) preheader = outside;
        }
        result.preheaders[k] = preheader;
        u64 *reads = result.reads + (u64)words * k;
        result.exit_firsts[k] = result.exits.count;
        for (u32 j = i; j <= last_idx; j++) {
            u32 b = g->order[j];
            U32_Array *list = &ir->block_instructions[b];
            for (u32 m = 0; m < list->count; m++) {
                u32 v = list->items[m];
                if (ir->ops[v] != IR_PHI) X64_FOR_EACH_OPERAND(ir, v, operand, { bit_set(reads, operand); });
            }
            u32 targets[2];
            u32 target_count = ir_successors(ir, b, targets);
            for (u32 t = 0; t < target_count; t++) {
                // The moves of the phis of a target read their operands at the end of this block.
                U32_Array *predecessors = &ir->block_predecessors[targets[t]];
                u32 at = 0;
                while (at < predecessors->count && predecessors->items[at] != b) at++;
                U32_Array *phis = &ir->block_instructions[targets[t]];
                for (u32 m = 0; m < phis->count && ir->ops[phis->items[m]] == IR_PHI && at < predecessors->count; m++) {
                    u32 operand = ir->extra.items[ir->c[phis->items[m]] + 1 + at];
                    if (x64_has_location(ir, operand)) bit_set(reads, operand);
                }
                u32 place = index[targets[t]];
                if (place >= i && place <= last_idx) continue;
                bool known = false;
                for (u32 e = result.exit_firsts[k]; e < result.exits.count && !known; e++) known = result.exits.items[e] == targets[t];
                if (!known) u32_array_push(arena, &result.exits, targets[t]);
            }
        }
        result.exit_counts[k] = result.exits.count - result.exit_firsts[k];
    }
    *out = result;
}

// The outermost loop around the interval from start to end where the value
// can leave its register: the value comes before the loop and the loop does
// not read it. IR_NO_VALUE if none.
static u32 hole_loop_find(Generator *g, const Loops *loops, u32 words, u32 x, u32 start, u32 end) {
    u32 result = IR_NO_VALUE;
    for (u32 k = 0; k < loops->count && result == IR_NO_VALUE && loops->starts[k] <= start; k++) {
        bool around = loops->starts[k] <= start && end <= loops->ends[k];
        if (around && g->interval_starts[x] < loops->starts[k] && !bit_get(loops->reads + (u64)words * k, x)) result = k;
    }
    return result;
}

// The hole of the value at the loop, or IR_NO_VALUE.
static u32 hole_of(Generator *g, u32 x, u32 loop) {
    u32 result = IR_NO_VALUE;
    for (u32 h = g->hole_firsts[x]; h != IR_NO_VALUE && result == IR_NO_VALUE; h = g->holes.items[h + HOLE_NEXT]) {
        if (g->holes.items[h + HOLE_LOOP] == loop) result = h;
    }
    return result;
}

static bool preheader_dominates_exits(const Ir_Cfg *cfg, const Loops *loops, u32 loop, u32 x, const u64 *live_in, u32 words) {
    u32 preheader = loops->preheaders[loop];
    bool ok = preheader != NO_BLOCK && cfg != NULL;
    for (u32 e = 0; ok && e < loops->exit_counts[loop]; e++) {
        u32 exit = loops->exits.items[loops->exit_firsts[loop] + e];
        if (bit_get(live_in + (u64)words * exit, x) && !ir_cfg_dominates(cfg, preheader, exit)) ok = false;
    }
    return ok;
}

// What a new hole costs: the store (at preheader or definition) and a
// load at each exit of the loop where the value is live, each by its depth.
// A lender dead at every exit of the loop needs neither store nor load.
static u64 hole_cost(Generator *g, const Ir_Cfg *cfg, const Loops *loops, u32 loop, u32 x, const u64 *live_in, u32 words, const u32 *depth) {
    u64 result = 0;
    if (hole_of(g, x, loop) == IR_NO_VALUE) {
        u64 load_cost = 0;
        for (u32 e = 0; e < loops->exit_counts[loop]; e++) {
            u32 exit = loops->exits.items[loops->exit_firsts[loop] + e];
            if (bit_get(live_in + (u64)words * exit, x)) load_cost += depth_weight(depth[exit]);
        }
        if (load_cost > 0) {
            result = load_cost;
            u32 preheader = loops->preheaders[loop];
            if (preheader != NO_BLOCK && (depth[preheader] < depth[g->ir->blocks[x]] || g->ir->ops[x] == IR_PHI) &&
                preheader_dominates_exits(cfg, loops, loop, x, live_in, words)) {
                result += depth_weight(depth[preheader]);
            } else if (g->hole_firsts[x] == IR_NO_VALUE) {
                result += depth_weight(depth[g->ir->blocks[x]]);
            }
        }
    }
    return result;
}

// Live-range stack-slot coloring for IR_SLOT frame allocations: computes slot
// provenance, escape status, local points-to dependencies, forward+backward CFG
// liveness (covering loops and lexical block exits), and deterministically packs
// non-overlapping slots largest-first to minimize stack frame size.
static bool slot_address_passthrough(Ir_Op op) {
    return op == IR_ADD || op == IR_SUBTRACT || op == IR_OR || op == IR_AND || op == IR_XOR ||
           op == IR_CONVERT || op == IR_BITCAST || op == IR_SELECT || op == IR_PHI;
}

static bool slot_is_compare(Ir_Op op) {
    return op == IR_EQUAL || op == IR_NOT_EQUAL || op == IR_LESS || op == IR_LESS_EQUAL ||
           op == IR_GREATER || op == IR_GREATER_EQUAL;
}

static bool slot_call_arg_in_memory(Program *program, u32 callee, u32 place) {
    bool result = false;
    if (callee < program->procedure_count && !program->procedure_imports[callee]) {
        Types *types = &program->types;
        u32 type = program->procedure_types[callee];
        if (!type_call_is_sysv_c(types, type) && !type_call_is_win64(types, type)) {
            u32 shift = results_in_memory(types, type) ? 1 : 0;
            u32 index = place - shift;
            if (place >= shift && index < types->field_counts[type]) {
                result = type_in_memory(types, types->field_types[types->field_firsts[type] + index]);
            }
        }
    }
    return result;
}

static void slot_origin_merge(u32 *dest, u32 src, u8 *escape, u32 slot_count, bool *changed) {
    const u32 SLOT_MULTI = 0xFFFFFFFEu;
    if (src == IR_NO_VALUE) {
        // Nothing to propagate.
    } else if (src == SLOT_MULTI) {
        if (*dest < slot_count) escape[*dest] = 2;
        if (*dest != SLOT_MULTI) {
            *dest = SLOT_MULTI;
            *changed = true;
        }
    } else if (*dest == IR_NO_VALUE) {
        *dest = src;
        *changed = true;
    } else if (*dest != src) {
        if (*dest < slot_count) escape[*dest] = 2;
        escape[src] = 2;
        if (*dest != SLOT_MULTI) {
            *dest = SLOT_MULTI;
            *changed = true;
        }
    }
}

static void x64_allocate_slots(Generator *g, Arena *scratch, u32 max_position, u32 *spill_offset_out) {
    Ir *ir = g->ir;
    Program *program = g->program;
    u32 n = ir->count;
    u32 *slot_index = ARENA_PUSH_ARRAY(scratch, u32, n + 1);
    u32 *slot_values = ARENA_PUSH_ARRAY(scratch, u32, n + 1);
    u32 slot_count = 0;
    for (u32 v = 0; v < n; v++) {
        if (ir->ops[v] == IR_SLOT) {
            slot_index[v] = slot_count;
            slot_values[slot_count++] = v;
        } else {
            slot_index[v] = IR_NO_VALUE;
        }
    }
    if (slot_count == 0) {
        *spill_offset_out = 0;
        return;
    }

    u32 *origin = ARENA_PUSH_ARRAY(scratch, u32, n + 1);
    for (u32 v = 0; v < n; v++) origin[v] = slot_index[v];
    // slot_points[si]: tracks which slot address was stored inside slot si
    // (IR_NO_VALUE, a single slot index, or SLOT_MULTI).
    u32 *slot_points = ARENA_PUSH_ARRAY(scratch, u32, slot_count + 1);
    for (u32 si = 0; si < slot_count; si++) slot_points[si] = IR_NO_VALUE;

    // escape[si]: 0 = non-escaping, 1 = call-pointer-escaped (bounded by IR_SLOT_END if nested),
    // 2 = hard-escaped (stored to non-local memory, returned, volatile/#secure, multi-slot merge).
    u8 *escape = ARENA_PUSH_ARRAY(scratch, u8, slot_count + 1);
    u8 *contents_escaped = ARENA_PUSH_ARRAY(scratch, u8, slot_count + 1);
    u8 *has_slot_end = ARENA_PUSH_ARRAY(scratch, u8, slot_count + 1);
    u8 *used_any = ARENA_PUSH_ARRAY(scratch, u8, slot_count + 1);

    // 1. Propagate slot provenance across address arithmetic, conversions, selects,
    // phis, and store->load / copy chains through local slots (e.g. raw_data(arr[:])
    // or copies_split 8-byte loads/stores of slices/structs holding stack pointers).
    bool changed = true;
    while (changed) {
        changed = false;
        for (u32 i = 0; i < g->order_count; i++) {
            U32_Array *list = &ir->block_instructions[g->order[i]];
            for (u32 k = 0; k < list->count; k++) {
                u32 v = list->items[k];
                Ir_Op op = (Ir_Op)ir->ops[v];
                if (slot_address_passthrough(op)) {
                    IR_FOR_EACH_OPERAND(ir, v, u, {
                        if (u < n && origin[u] != IR_NO_VALUE) {
                            slot_origin_merge(&origin[v], origin[u], escape, slot_count, &changed);
                        }
                    });
                } else if (op == IR_STORE || op == IR_VECTOR_STORE) {
                    u32 dst = ir_operand(ir, ir->a[v]);
                    u32 val = ir_operand(ir, ir->b[v]);
                    if (dst < n && origin[dst] < slot_count && val < n && origin[val] != IR_NO_VALUE) {
                        slot_origin_merge(&slot_points[origin[dst]], origin[val], escape, slot_count, &changed);
                    }
                } else if (op == IR_COPY || op == IR_MOVE) {
                    u32 dst = ir_operand(ir, ir->a[v]);
                    u32 src = ir_operand(ir, ir->b[v]);
                    if (dst < n && origin[dst] < slot_count && src < n && origin[src] < slot_count) {
                        slot_origin_merge(&slot_points[origin[dst]], slot_points[origin[src]], escape, slot_count, &changed);
                    }
                } else if (op == IR_LOAD) {
                    u32 addr = ir_operand(ir, ir->a[v]);
                    if (addr < n && origin[addr] < slot_count && slot_points[origin[addr]] != IR_NO_VALUE && ir->types[v] == IR_64) {
                        slot_origin_merge(&origin[v], slot_points[origin[addr]], escape, slot_count, &changed);
                    }
                } else if (op == IR_VECTOR_LOAD) {
                    u32 addr = ir_operand(ir, ir->a[v]);
                    if (addr < n && origin[addr] < slot_count && slot_points[origin[addr]] != IR_NO_VALUE) {
                        u32 sp = slot_points[origin[addr]];
                        if (sp < slot_count && escape[sp] < 2) escape[sp] = 2;
                    }
                }
            }
        }
    }

    // 2. Analyze uses, escapes, volatile/#secure barriers, and local points-to edges.
    U32_Array pt_from = {0};
    U32_Array pt_to = {0};
    U32_Array copy_from = {0};
    U32_Array copy_to = {0};
    for (u32 i = 0; i < g->order_count; i++) {
        U32_Array *list = &ir->block_instructions[g->order[i]];
        for (u32 k = 0; k < list->count; k++) {
            u32 v = list->items[k];
            Ir_Op op = (Ir_Op)ir->ops[v];
            if (op == IR_SLOT_END) {
                u32 s = ir_operand(ir, ir->a[v]);
                if (s < n && origin[s] < slot_count) has_slot_end[origin[s]] = 1;
                continue;
            }
            if (op == IR_STORE || op == IR_VECTOR_STORE) {
                bool vol = op == IR_STORE && (ir->b2[v] & STORE_VOLATILE) != 0;
                u32 dst = ir_operand(ir, ir->a[v]);
                u32 val = ir_operand(ir, ir->b[v]);
                u32 idx = ir_operand(ir, ir->c[v]);
                if (dst < n && origin[dst] < slot_count) {
                    used_any[origin[dst]] = 1;
                    if (vol) escape[origin[dst]] = 2;
                }
                if (idx < n && origin[idx] < slot_count) {
                    used_any[origin[idx]] = 1;
                    if (vol) escape[origin[idx]] = 2;
                }
                if (val < n && origin[val] < slot_count) {
                    u32 src_si = origin[val];
                    used_any[src_si] = 1;
                    if (dst < n && origin[dst] < slot_count && !vol) {
                        u32_array_push(scratch, &pt_from, origin[dst]);
                        u32_array_push(scratch, &pt_to, src_si);
                    } else {
                        escape[src_si] = 2;
                    }
                }
            } else if (op == IR_LOAD || op == IR_VECTOR_LOAD || op == IR_VECTOR_MASK) {
                bool vol = op == IR_LOAD && (ir->b2[v] & LOAD_VOLATILE) != 0;
                IR_FOR_EACH_OPERAND(ir, v, u, {
                    if (u < n && origin[u] < slot_count) {
                        used_any[origin[u]] = 1;
                        if (vol) escape[origin[u]] = 2;
                    }
                });
            } else if (op == IR_COPY || op == IR_MOVE) {
                bool vol = op == IR_COPY && (ir->b2[v] & COPY_VOLATILE) != 0;
                u32 dst = ir_operand(ir, ir->a[v]);
                u32 src = ir_operand(ir, ir->b[v]);
                if (dst < n && origin[dst] < slot_count) {
                    used_any[origin[dst]] = 1;
                    if (vol) escape[origin[dst]] = 2;
                }
                if (src < n && origin[src] < slot_count) {
                    used_any[origin[src]] = 1;
                    if (vol) escape[origin[src]] = 2;
                    if (dst < n && origin[dst] < slot_count) {
                        u32_array_push(scratch, &copy_to, origin[dst]);
                        u32_array_push(scratch, &copy_from, origin[src]);
                    } else {
                        contents_escaped[origin[src]] = 2;
                    }
                }
                if (op == IR_MOVE) {
                    u32 cnt = ir_operand(ir, ir->c[v]);
                    if (cnt < n && origin[cnt] < slot_count) {
                        used_any[origin[cnt]] = 1;
                        escape[origin[cnt]] = 2;
                    }
                }
            } else if (op == IR_ZERO || op == IR_VECTOR) {
                IR_FOR_EACH_OPERAND(ir, v, u, {
                    if (u < n && origin[u] < slot_count) used_any[origin[u]] = 1;
                });
            } else if (op == IR_FILL) {
                // #secure / mem_zero_volatile: never merge or share slot.
                IR_FOR_EACH_OPERAND(ir, v, u, {
                    if (u < n && origin[u] < slot_count) {
                        used_any[origin[u]] = 1;
                        escape[origin[u]] = 2;
                    }
                });
            } else if (op == IR_CALL || op == IR_CALL_INDIRECT) {
                u32 callee = op == IR_CALL ? ir->a[v] : NO_PROCEDURE;
                bool hidden_ret = op == IR_CALL && callee < program->procedure_count &&
                                  results_in_memory(&program->types, program->procedure_types[callee]);
                if (op == IR_CALL_INDIRECT) {
                    u32 fn = ir_operand(ir, ir->a[v]);
                    u32 res_slot = ir_operand(ir, ir->b[v]);
                    if (fn < n && origin[fn] < slot_count) {
                        used_any[origin[fn]] = 1;
                        escape[origin[fn]] = 2;
                    }
                    if (res_slot < n && origin[res_slot] < slot_count) used_any[origin[res_slot]] = 1;
                }
                u32 arg_list = ir->c[v];
                if (arg_list != IR_NO_VALUE) {
                    u32 arg_count = ir->extra.items[arg_list];
                    for (u32 ai = 0; ai < arg_count; ai++) {
                        u32 arg = ir_operand(ir, ir->extra.items[arg_list + 1 + ai]);
                        if (arg >= n || origin[arg] >= slot_count) continue;
                        u32 si = origin[arg];
                        used_any[si] = 1;
                        if (hidden_ret && ai == 0) {
                            // Compiler-created hidden return slot: callee only writes results.
                        } else if (op == IR_CALL && slot_call_arg_in_memory(program, callee, ai)) {
                            // Read-only by-value memory parameter: slot address never escapes,
                            // though pointers stored inside the value may be read by the callee.
                            if (contents_escaped[si] < 1) contents_escaped[si] = 1;
                        } else {
                            if (escape[si] < 1) escape[si] = 1;
                            if (contents_escaped[si] < 1) contents_escaped[si] = 1;
                        }
                    }
                }
            } else if (slot_address_passthrough(op) || slot_is_compare(op)) {
                IR_FOR_EACH_OPERAND(ir, v, u, {
                    if (u < n && origin[u] < slot_count) used_any[origin[u]] = 1;
                });
            } else {
                IR_FOR_EACH_OPERAND(ir, v, u, {
                    if (u < n && origin[u] < slot_count) {
                        used_any[origin[u]] = 1;
                        escape[origin[u]] = 2;
                    }
                });
            }
        }
    }

    // 3. Propagate local points-to and copy containment so any slot whose address
    // was stored into another local slot stays live throughout its holder's lifetime.
    u32 swords = (slot_count + 63) / 64;
    u64 *pt_bits = NULL;
    if (pt_from.count > 0) {
        if (slot_count <= 512) {
            pt_bits = ARENA_PUSH_ARRAY(scratch, u64, (u64)slot_count * swords);
            for (u32 e = 0; e < pt_from.count; e++) {
                bit_set(pt_bits + (u64)pt_from.items[e] * swords, pt_to.items[e]);
            }
            bool pt_changed = true;
            while (pt_changed) {
                pt_changed = false;
                for (u32 e = 0; e < copy_from.count; e++) {
                    u64 *dst_bits = pt_bits + (u64)copy_to.items[e] * swords;
                    u64 *src_bits = pt_bits + (u64)copy_from.items[e] * swords;
                    for (u32 w = 0; w < swords; w++) {
                        u64 next = dst_bits[w] | src_bits[w];
                        if (next != dst_bits[w]) {
                            dst_bits[w] = next;
                            pt_changed = true;
                        }
                    }
                }
                for (u32 s = 0; s < slot_count; s++) {
                    u64 *s_bits = pt_bits + (u64)s * swords;
                    for (u32 t = 0; t < slot_count; t++) {
                        if (!bit_get(s_bits, t)) continue;
                        u64 *t_bits = pt_bits + (u64)t * swords;
                        for (u32 w = 0; w < swords; w++) {
                            u64 next = s_bits[w] | t_bits[w];
                            if (next != s_bits[w]) {
                                s_bits[w] = next;
                                pt_changed = true;
                            }
                        }
                        if (contents_escaped[s] > escape[t]) {
                            escape[t] = contents_escaped[s];
                            pt_changed = true;
                        }
                        if (contents_escaped[s] > contents_escaped[t]) {
                            contents_escaped[t] = contents_escaped[s];
                            pt_changed = true;
                        }
                        if (escape[s] > escape[t]) {
                            escape[t] = escape[s];
                            pt_changed = true;
                        }
                    }
                }
            }
        } else {
            // Large frame fallback: conservatively hard-escape pointed-to targets.
            for (u32 e = 0; e < pt_to.count; e++) escape[pt_to.items[e]] = 2;
        }
    }

    // 4. Compact to active (referenced) slots only; unreferenced slots take 0 bytes.
    u32 *active_of = ARENA_PUSH_ARRAY(scratch, u32, slot_count + 1);
    u32 *active_slot = ARENA_PUSH_ARRAY(scratch, u32, slot_count + 1);
    u32 active_count = 0;
    for (u32 si = 0; si < slot_count; si++) {
        if (used_any[si]) {
            active_of[si] = active_count;
            active_slot[active_count++] = si;
        } else {
            active_of[si] = IR_NO_VALUE;
        }
    }
    if (active_count == 0) {
        *spill_offset_out = 0;
        return;
    }

    // 5. Compute per-block active slot uses and exact forward+backward CFG liveness.
    u32 blocks = ir->block_count;
    u32 awords = (active_count + 63) / 64;
    u64 *use_bits = ARENA_PUSH_ARRAY(scratch, u64, (u64)blocks * awords);
    u64 *reach_in = ARENA_PUSH_ARRAY(scratch, u64, (u64)blocks * awords);
    u64 *reach_out = ARENA_PUSH_ARRAY(scratch, u64, (u64)blocks * awords);
    u64 *live_in = ARENA_PUSH_ARRAY(scratch, u64, (u64)blocks * awords);
    u64 *live_out = ARENA_PUSH_ARRAY(scratch, u64, (u64)blocks * awords);
    u32 *slot_start = ARENA_PUSH_ARRAY(scratch, u32, active_count + 1);
    u32 *slot_end = ARENA_PUSH_ARRAY(scratch, u32, active_count + 1);
    for (u32 ai = 0; ai < active_count; ai++) {
        slot_start[ai] = 0xFFFFFFFFu;
        slot_end[ai] = 0;
    }
    for (u32 i = 0; i < g->order_count; i++) {
        u32 b = g->order[i];
        u64 *ub = use_bits + (u64)b * awords;
        U32_Array *list = &ir->block_instructions[b];
        for (u32 k = 0; k < list->count; k++) {
            u32 v = list->items[k];
            Ir_Op op = (Ir_Op)ir->ops[v];
            u32 at = g->positions[v];
            if (op == IR_SLOT_END) {
                u32 s = ir_operand(ir, ir->a[v]);
                if (s < n && origin[s] < slot_count) {
                    u32 si = origin[s];
                    u32 ai = active_of[si];
                    // Extend call-pointer-escaped nested-scope slots through their scope end.
                    if (ai != IR_NO_VALUE && escape[si] == 1) {
                        bit_set(ub, ai);
                        if (at < slot_start[ai]) slot_start[ai] = at;
                        if (at > slot_end[ai]) slot_end[ai] = at;
                    }
                }
                continue;
            }
            IR_FOR_EACH_OPERAND(ir, v, u, {
                if (u < n && origin[u] < slot_count) {
                    u32 si = origin[u];
                    u32 ai = active_of[si];
                    if (ai != IR_NO_VALUE) {
                        bit_set(ub, ai);
                        if (at < slot_start[ai]) slot_start[ai] = at;
                        if (at > slot_end[ai]) slot_end[ai] = at;
                        if (pt_bits != NULL) {
                            u64 *s_bits = pt_bits + (u64)si * swords;
                            for (u32 t = 0; t < slot_count; t++) {
                                if (bit_get(s_bits, t) && active_of[t] != IR_NO_VALUE) {
                                    u32 tai = active_of[t];
                                    bit_set(ub, tai);
                                    if (at < slot_start[tai]) slot_start[tai] = at;
                                    if (at > slot_end[tai]) slot_end[tai] = at;
                                }
                            }
                        }
                    }
                }
            });
        }
    }

    // Forward+backward CFG liveness (skipped for single-block acyclic procedures).
    u32 single_targets[2];
    bool single_acyclic = g->order_count == 1 && ir_successors(ir, g->order[0], single_targets) == 0;
    if (!single_acyclic) {
        // Forward reachability from uses.
        bool fchanged = true;
        while (fchanged) {
            fchanged = false;
            for (u32 i = 0; i < g->order_count; i++) {
                u32 b = g->order[i];
                u64 *rin = reach_in + (u64)b * awords;
                u64 *rout = reach_out + (u64)b * awords;
                u64 *ub = use_bits + (u64)b * awords;
                U32_Array *preds = &ir->block_predecessors[b];
                for (u32 p = 0; p < preds->count; p++) {
                    u32 pred = preds->items[p];
                    if (pred < blocks) {
                        u64 *prout = reach_out + (u64)pred * awords;
                        for (u32 w = 0; w < awords; w++) rin[w] |= prout[w];
                    }
                }
                for (u32 w = 0; w < awords; w++) {
                    u64 next = rin[w] | ub[w];
                    if (next != rout[w]) {
                        rout[w] = next;
                        fchanged = true;
                    }
                }
            }
        }

        // Backward reachability to uses.
        bool bchanged = true;
        while (bchanged) {
            bchanged = false;
            for (u32 i = g->order_count; i > 0; i--) {
                u32 b = g->order[i - 1];
                u64 *lin = live_in + (u64)b * awords;
                u64 *lout = live_out + (u64)b * awords;
                u64 *ub = use_bits + (u64)b * awords;
                u32 targets[2];
                u32 tcount = ir_successors(ir, b, targets);
                for (u32 t = 0; t < tcount; t++) {
                    u64 *tlin = live_in + (u64)targets[t] * awords;
                    for (u32 w = 0; w < awords; w++) lout[w] |= tlin[w];
                }
                for (u32 w = 0; w < awords; w++) {
                    u64 next = lout[w] | ub[w];
                    if (next != lin[w]) {
                        lin[w] = next;
                        bchanged = true;
                    }
                }
            }
        }

        // Extend intervals across every block where (reach && live) holds (automatically
        // spans entire loop bodies for any slot used across or inside loops).
        for (u32 i = 0; i < g->order_count; i++) {
            u32 b = g->order[i];
            u64 *rin = reach_in + (u64)b * awords;
            u64 *rout = reach_out + (u64)b * awords;
            u64 *lin = live_in + (u64)b * awords;
            u64 *lout = live_out + (u64)b * awords;
            u32 bstart = g->block_starts[b];
            u32 bend = g->block_ends[b];
            for (u32 w = 0; w < awords; w++) {
                u64 in_live = rin[w] & lin[w];
                while (in_live != 0) {
                    u32 bit = ctz64(in_live);
                    u32 ai = (w << 6) + bit;
                    if (bstart < slot_start[ai]) slot_start[ai] = bstart;
                    if (bstart > slot_end[ai]) slot_end[ai] = bstart;
                    in_live &= in_live - 1;
                }
                u64 out_live = rout[w] & lout[w];
                while (out_live != 0) {
                    u32 bit = ctz64(out_live);
                    u32 ai = (w << 6) + bit;
                    if (bend < slot_start[ai]) slot_start[ai] = bend;
                    if (bend > slot_end[ai]) slot_end[ai] = bend;
                    out_live &= out_live - 1;
                }
            }
        }
    }

    for (u32 ai = 0; ai < active_count; ai++) {
        u32 si = active_slot[ai];
        if (escape[si] >= 2) {
            slot_start[ai] = 0;
            slot_end[ai] = max_position;
        } else if (escape[si] == 1 && !has_slot_end[si]) {
            slot_end[ai] = max_position;
        }
    }

    // 6. Sort active slots largest-first (tie-break by value index) and pack greedily.
    u32 *slot_sizes = ARENA_PUSH_ARRAY(scratch, u32, active_count + 1);
    u32 *order = ARENA_PUSH_ARRAY(scratch, u32, active_count + 1);
    for (u32 ai = 0; ai < active_count; ai++) {
        u32 v = slot_values[active_slot[ai]];
        u32 raw = ir->a[v] < 8 ? 8 : ir->a[v];
        slot_sizes[ai] = (raw + 7) & ~(u32)7;
        order[ai] = ai;
    }
    for (u32 i = 1; i < active_count; i++) {
        u32 key = order[i];
        u32 key_size = slot_sizes[key];
        u32 key_v = slot_values[active_slot[key]];
        u32 j = i;
        while (j > 0) {
            u32 prev = order[j - 1];
            u32 prev_size = slot_sizes[prev];
            u32 prev_v = slot_values[active_slot[prev]];
            if (prev_size < key_size || (prev_size == key_size && prev_v > key_v)) {
                order[j] = prev;
                j--;
            } else {
                break;
            }
        }
        order[j] = key;
    }

    u32 *placed_base = ARENA_PUSH_ARRAY(scratch, u32, active_count + 1);
    u32 max_end = 0;
    for (u32 i = 0; i < active_count; i++) {
        u32 ai = order[i];
        u32 sz = slot_sizes[ai];
        u32 s_start = slot_start[ai];
        u32 s_end = slot_end[ai];
        u32 cand = 0;
        if (i < 1024) {
            bool conflict = true;
            while (conflict) {
                conflict = false;
                for (u32 j = 0; j < i; j++) {
                    u32 pj = order[j];
                    if (s_start <= slot_end[pj] && slot_start[pj] <= s_end) {
                        u32 pbase = placed_base[pj];
                        u32 pend = pbase + slot_sizes[pj];
                        if (cand < pend && pbase < cand + sz) {
                            cand = (pend + 7) & ~(u32)7;
                            conflict = true;
                        }
                    }
                }
            }
        } else {
            cand = max_end;
        }
        placed_base[ai] = cand;
        u32 end = cand + sz;
        if (end > max_end) max_end = end;
        u32 v = slot_values[active_slot[ai]];
        g->locations[v].offset = -(i32)end;
    }
    *spill_offset_out = max_end;
}

void x64_allocate(Generator *g, const Ir_Cfg *cfg) {
    Ir *ir = g->ir;
    u32 n = ir->count;
    u32 words = (n + 63) / 64;
    g->positions = ARENA_PUSH_ARRAY_UNINITIALIZED(g->arena, u32, n);
    g->block_starts = ARENA_PUSH_ARRAY_UNINITIALIZED(g->arena, u32, ir->block_count);
    g->block_ends = ARENA_PUSH_ARRAY_UNINITIALIZED(g->arena, u32, ir->block_count);
    g->interval_starts = ARENA_PUSH_ARRAY_UNINITIALIZED(g->arena, u32, n);
    g->interval_ends = ARENA_PUSH_ARRAY_UNINITIALIZED(g->arena, u32, n);
    g->locations = ARENA_PUSH_ARRAY_UNINITIALIZED(g->arena, Location, n);
    bool has_slots = false;
    bool has_v128 = false;
    for (u32 v = 0; v < n; v++) {
        g->locations[v].reg = NO_REGISTER;
        g->locations[v].offset = 0;
        g->interval_starts[v] = 0xFFFFFFFFu;
        g->interval_ends[v] = 0;
        if (ir->ops[v] == IR_SLOT) has_slots = true;
        if (ir->types[v] == IR_V128) has_v128 = true;
    }

    // Positions: two for each instruction, in the order of the blocks.
    // Collect opcode flags, calls, and release clobber sites in this same pass.
    Temp scratch = scratch_begin(&g->arena, 1);
    u32 calls_buf[16];
    u32 *calls = calls_buf;
    u32 calls_cap = 16;
    u32 call_count = 0;
    u32 r10_w_buf[16], r10_b_buf[16];
    u32 *r10_writes = r10_w_buf, *r10_write_blocks = r10_b_buf;
    u32 r10_cap = 16, r10_write_count = 0;
    u32 rdx_w_buf[16], rdx_b_buf[16];
    u32 *rdx_writes = rdx_w_buf, *rdx_write_blocks = rdx_b_buf;
    u32 rdx_cap = 16, rdx_write_count = 0;
    u32 r11_w_buf[16], r11_b_buf[16];
    u32 *r11_writes = r11_w_buf, *r11_write_blocks = r11_b_buf;
    u32 r11_cap = 16, r11_write_count = 0;
    bool has_phis = false;
    bool has_loads = false;
    bool has_add64 = false;
    bool has_mul64 = false;
    bool has_shift_or_mul = false;
    bool has_and = false;
    bool has_cmp = false;
    u32 position = 2;
    for (u32 i = 0; i < g->order_count; i++) {
        u32 b = g->order[i];
        g->block_starts[b] = position;
        position += 2;
        U32_Array *list = &ir->block_instructions[b];
        for (u32 k = 0; k < list->count; k++) {
            u32 v = list->items[k];
            Ir_Op op = (Ir_Op)ir->ops[v];
            u32 pos = op == IR_PHI ? g->block_starts[b] : position;
            g->positions[v] = pos;
            if (op != IR_PHI) position += 2;
            if (x64_is_call(op)) {
                if (call_count == calls_cap) {
                    u32 ncap = n + 1;
                    u32 *nc = ARENA_PUSH_ARRAY_UNINITIALIZED(scratch.arena, u32, ncap);
                    memcpy(nc, calls, sizeof(u32) * call_count);
                    calls = nc;
                    calls_cap = ncap;
                }
                calls[call_count++] = pos;
            }
            if (g->release) {
                if (x64_is_call(op) || op == IR_RESULT || op == IR_ATOMIC || op == IR_CPUID) {
                    if (r10_write_count == r10_cap) {
                        u32 ncap = n + 1;
                        u32 *nw = ARENA_PUSH_ARRAY_UNINITIALIZED(scratch.arena, u32, ncap);
                        u32 *nb = ARENA_PUSH_ARRAY_UNINITIALIZED(scratch.arena, u32, ncap);
                        memcpy(nw, r10_writes, sizeof(u32) * r10_write_count);
                        memcpy(nb, r10_write_blocks, sizeof(u32) * r10_write_count);
                        r10_writes = nw;
                        r10_write_blocks = nb;
                        r10_cap = ncap;
                    }
                    r10_writes[r10_write_count] = pos;
                    r10_write_blocks[r10_write_count] = b;
                    r10_write_count++;
                }
                u32 next = k + 1 < list->count ? list->items[k + 1] : IR_NO_VALUE;
                if (rdx_writes_at(ir, v, next)) {
                    if (rdx_write_count == rdx_cap) {
                        u32 ncap = n + 1;
                        u32 *nw = ARENA_PUSH_ARRAY_UNINITIALIZED(scratch.arena, u32, ncap);
                        u32 *nb = ARENA_PUSH_ARRAY_UNINITIALIZED(scratch.arena, u32, ncap);
                        memcpy(nw, rdx_writes, sizeof(u32) * rdx_write_count);
                        memcpy(nb, rdx_write_blocks, sizeof(u32) * rdx_write_count);
                        rdx_writes = nw;
                        rdx_write_blocks = nb;
                        rdx_cap = ncap;
                    }
                    rdx_writes[rdx_write_count] = pos;
                    rdx_write_blocks[rdx_write_count] = b;
                    rdx_write_count++;
                }
                if (r11_writes_at(ir, v)) {
                    if (r11_write_count == r11_cap) {
                        u32 ncap = n + 1;
                        u32 *nw = ARENA_PUSH_ARRAY_UNINITIALIZED(scratch.arena, u32, ncap);
                        u32 *nb = ARENA_PUSH_ARRAY_UNINITIALIZED(scratch.arena, u32, ncap);
                        memcpy(nw, r11_writes, sizeof(u32) * r11_write_count);
                        memcpy(nb, r11_write_blocks, sizeof(u32) * r11_write_count);
                        r11_writes = nw;
                        r11_write_blocks = nb;
                        r11_cap = ncap;
                    }
                    r11_writes[r11_write_count] = pos;
                    r11_write_blocks[r11_write_count] = b;
                    r11_write_count++;
                }
            }
            if (op == IR_PHI) has_phis = true;
            else if (op == IR_LOAD) has_loads = true;
            else if (op == IR_ADD && ir->types[v] == IR_64) has_add64 = true;
            else if (op == IR_MULTIPLY) {
                has_shift_or_mul = true;
                if (ir->types[v] == IR_64) has_mul64 = true;
            } else if (op == IR_SHIFT_LEFT) has_shift_or_mul = true;
            else if (op == IR_AND) has_and = true;
            else if (op == IR_EQUAL || op == IR_NOT_EQUAL || op == IR_LESS || op == IR_LESS_EQUAL || op == IR_GREATER || op == IR_GREATER_EQUAL) has_cmp = true;
        }
        g->block_ends[b] = position;
        position += 2;
    }

    // Liveness by blocks, to a fixed point (trivially empty for 1-block acyclic procedures).
    u32 single_targets[2];
    bool single_acyclic = g->order_count == 1 && g->order[0] == 0 && ir_successors(ir, 0, single_targets) == 0;
    u64 *live_in = NULL;
    u64 *live_out = NULL;
    if (single_acyclic) {
        if (g->release && call_count > 0) {
            live_in = ARENA_PUSH_ARRAY(scratch.arena, u64, words + 1);
            live_out = live_in;
        }
    } else {
        live_in = ARENA_PUSH_ARRAY(scratch.arena, u64, (u64)words * ir->block_count);
        live_out = ARENA_PUSH_ARRAY(scratch.arena, u64, (u64)words * ir->block_count);
        u64 *live = ARENA_PUSH_ARRAY_UNINITIALIZED(scratch.arena, u64, words + 1);
        bool changed = true;
        while (changed) {
            changed = false;
            for (u32 i = g->order_count; i > 0; i--) {
                u32 b = g->order[i - 1];
                u64 *out = live_out + (u64)words * b;
                u32 targets[2];
                u32 count = ir_successors(ir, b, targets);
                for (u32 t = 0; t < count; t++) {
                    u32 target = targets[t];
                    u64 *in = live_in + (u64)words * target;
                    for (u32 w = 0; w < words; w++) out[w] |= in[w];
                    // The operands of the phis of the target that come from this block.
                    U32_Array *predecessors = &ir->block_predecessors[target];
                    u32 index = 0;
                    while (index < predecessors->count && predecessors->items[index] != b) index++;
                    U32_Array *list = &ir->block_instructions[target];
                    for (u32 k = 0; k < list->count && ir->ops[list->items[k]] == IR_PHI; k++) {
                        u32 operand = ir->extra.items[ir->c[list->items[k]] + 1 + index];
                        if (x64_has_location(ir, operand)) bit_set(out, operand);
                    }
                }
                for (u32 w = 0; w < words; w++) live[w] = out[w];
                U32_Array *list = &ir->block_instructions[b];
                for (u32 k = list->count; k > 0; k--) {
                    u32 v = list->items[k - 1];
                    live[v >> 6] &= ~((u64)1 << (v & 63));
                    if (ir->ops[v] != IR_PHI) X64_FOR_EACH_OPERAND(ir, v, operand, { bit_set(live, operand); });
                }
                u64 *in = live_in + (u64)words * b;
                for (u32 w = 0; w < words; w++) {
                    if (in[w] != live[w]) {
                        in[w] = live[w];
                        changed = true;
                    }
                }
            }
        }
    }

    u8 used_buf[64];
    u8 *used = NULL;
    if (g->release) {
        if (n < 64) {
            for (u32 v = 0; v <= n; v++) used_buf[v] = 0;
            used = used_buf;
        } else {
            used = ARENA_PUSH_ARRAY(scratch.arena, u8, n + 1);
        }
    }

    // One interval for each value: from its definition to its last use, and
    // over each block where it is live in or live out. Also record `used[]`
    // in release mode in the same pass.
    for (u32 i = 0; i < g->order_count; i++) {
        u32 b = g->order[i];
        U32_Array *list = &ir->block_instructions[b];
        for (u32 k = 0; k < list->count; k++) {
            u32 v = list->items[k];
            if (x64_has_location(ir, v)) {
                if (g->positions[v] < g->interval_starts[v]) g->interval_starts[v] = g->positions[v];
                if (g->positions[v] + 1 > g->interval_ends[v]) g->interval_ends[v] = g->positions[v] + 1;
            }
            if (ir->ops[v] != IR_PHI) {
                u32 at = g->positions[v];
                if (g->release) {
                    X64_FOR_EACH_OPERAND(ir, v, operand, {
                        if (at > g->interval_ends[operand]) g->interval_ends[operand] = at;
                        used[operand] = 1;
                    });
                } else {
                    X64_FOR_EACH_OPERAND(ir, v, operand, {
                        if (at > g->interval_ends[operand]) g->interval_ends[operand] = at;
                    });
                }
            } else if (g->release) {
                for (u32 o = 0; o < ir->extra.items[ir->c[v]]; o++) {
                    u32 operand = ir->extra.items[ir->c[v] + 1 + o];
                    if (operand < n) used[operand] = 1;
                }
            }
        }
        if (!single_acyclic) {
            u64 *in = live_in + (u64)words * b;
            u64 *out = live_out + (u64)words * b;
            u32 bstart = g->block_starts[b];
            u32 bend = g->block_ends[b];
            for (u32 w = 0; w < words; w++) {
                u64 iw = in[w];
                while (iw != 0) {
                    u32 v = (w << 6) + ctz64(iw);
                    if (v < n && bstart < g->interval_starts[v]) g->interval_starts[v] = bstart;
                    iw &= iw - 1;
                }
                u64 ow = out[w];
                while (ow != 0) {
                    u32 v = (w << 6) + ctz64(ow);
                    if (v < n && bend > g->interval_ends[v]) g->interval_ends[v] = bend;
                    ow &= ow - 1;
                }
            }
        }
    }

    // The prologue moves each parameter from its register at once, before
    // the first instruction: each interval starts there.
    U32_Array *entry_list = &ir->block_instructions[g->order[0]];
    for (u32 k = 0; k < entry_list->count; k++) {
        u32 v = entry_list->items[k];
        if (ir->ops[v] == IR_PARAMETER && g->interval_starts[v] != 0xFFFFFFFFu) g->interval_starts[v] = g->block_starts[g->order[0]];
    }

    u64 *weights = NULL;
    u64 *call_costs = NULL;
    u32 *phi_users = NULL;
    const u32 *depth = NULL;
    Loops loops = {0};
    if (g->release) {
        depth = cfg->block_depths;
        if (call_count > 0) {
            call_costs = ARENA_PUSH_ARRAY(scratch.arena, u64, n + 1);
            calls_crossed(g, live_out, words, depth, call_costs, scratch.arena);
            weights = spill_weights(g, depth, scratch.arena);
            for (u32 v = 0; v < n; v++) {
                u32 a = ir->a[v];
                if (ir->ops[v] == IR_CONVERT && a < n && ir->ops[a] == IR_CONSTANT && ir->types[a] == ir->types[v]) weights[v] = 1;
            }
        } else {
            g->crossing_first = NULL;
            g->crossing_count = NULL;
            g->crossing = (U32_Array){0};
        }
        if (has_phis) phi_users = phi_users_find(g, scratch.arena);
        if (cfg->loop_count > 0) loops_find(g, cfg, words, scratch.arena, &loops);
        if (loops.count > 0) {
            g->hole_firsts = ARENA_PUSH_ARRAY_UNINITIALIZED(g->arena, u32, n + 1);
            for (u32 v = 0; v < n; v++) g->hole_firsts[v] = IR_NO_VALUE;
        } else {
            g->hole_firsts = NULL;
        }
        g->lenders = ARENA_PUSH_ARRAY(g->arena, u8, n + 1);
        g->holes = (U32_Array){0};
    }
    // Comparisons fused into a following branch or integer select write no register.
    for (u32 i = 0; i < g->order_count && g->release && has_cmp; i++) {
        U32_Array *list = &ir->block_instructions[g->order[i]];
        for (u32 k = 0; k + 1 < list->count; k++) {
            u32 v = list->items[k];
            u32 next = list->items[k + 1];
            Ir_Op op = (Ir_Op)ir->ops[v];
            bool comparison = op == IR_EQUAL || op == IR_NOT_EQUAL || op == IR_LESS || op == IR_LESS_EQUAL || op == IR_GREATER || op == IR_GREATER_EQUAL;
            if (!comparison || ir->types[ir->a[v]] == IR_V128) continue;
            bool is_float_cmp = ir_type_is_float((Ir_Type)ir->types[ir->a[v]]);
            bool ordered = op != IR_EQUAL && op != IR_NOT_EQUAL;
            bool takes = is_float_cmp ? (ordered && ir->ops[next] == IR_BRANCH && ir->a[next] == v) :
                         ((ir->ops[next] == IR_BRANCH || (ir->ops[next] == IR_SELECT && !ir_type_is_float((Ir_Type)ir->types[next]))) && ir->a[next] == v);
            if (takes && g->interval_ends[v] <= g->positions[next]) used[v] = 0;
        }
    }
    // Fuse 64-bit unsigned carry chains:
    //   s = add a, b; c = (s < a); ext = convert(c); hi = add h, ext -> adc h, 0
    //   (or with hsum = add a_hi, b_hi before hi -> adc a_hi, b_hi; or standalone setb).
    if (g->release && has_add64 && has_cmp) g->carry_fused = ARENA_PUSH_ARRAY(g->arena, u8, n + 1);
    for (u32 i = 0; i < g->order_count && g->carry_fused != NULL; i++) {
        U32_Array *list = &ir->block_instructions[g->order[i]];
        for (u32 k = 0; k + 1 < list->count; k++) {
            u32 s = list->items[k];
            if (ir->ops[s] != IR_ADD || ir->types[s] != IR_64 || g->carry_fused[s] != 0) continue;
            u32 kc = next_emitted_index(ir, list, k);
            if (kc >= list->count) continue;
            u32 c = list->items[kc];
            if (!used[c] || ir->b2[c] != 0) continue;
            bool is_carry = (ir->ops[c] == IR_LESS && ir->a[c] == s && (ir->b[c] == ir->a[s] || ir->b[c] == ir->b[s])) ||
                            (ir->ops[c] == IR_GREATER && ir->b[c] == s && (ir->a[c] == ir->a[s] || ir->a[c] == ir->b[s]));
            if (!is_carry || ir->types[ir->a[c]] != IR_64) continue;
            u32 ke = next_emitted_index(ir, list, kc);
            bool has_ext = ke < list->count && ir->ops[list->items[ke]] == IR_CONVERT && ir->types[list->items[ke]] == IR_64 &&
                           ir->a[list->items[ke]] == c && g->interval_ends[c] <= g->positions[list->items[ke]];
            if (has_ext) {
                u32 ext = list->items[ke];
                u32 kh = next_emitted_index(ir, list, ke);
                bool matched_adc = false;
                if (kh < list->count) {
                    u32 hi = list->items[kh];
                    if (ir->ops[hi] == IR_ADD && ir->types[hi] == IR_64 && (ir->a[hi] == ext) != (ir->b[hi] == ext) &&
                        g->interval_ends[ext] <= g->positions[hi]) {
                        g->carry_fused[s] = 7;
                        g->carry_fused[c] = 1;
                        g->carry_fused[ext] = 2;
                        g->carry_fused[hi] = 3;
                        used[c] = 0;
                        used[ext] = 0;
                        u32 kept_op = ir->a[c] == s ? ir->b[c] : ir->a[c];
                        if (kept_op < n && g->interval_ends[kept_op] == g->positions[c]) g->interval_ends[kept_op] = g->positions[s];
                        matched_adc = true;
                        k = kh;
                    } else if (ir->ops[hi] == IR_ADD && ir->types[hi] == IR_64 && ir->a[hi] != ext && ir->b[hi] != ext) {
                        u32 hsum = hi;
                        u32 kh2 = next_emitted_index(ir, list, kh);
                        if (kh2 < list->count) {
                            u32 hi2 = list->items[kh2];
                            if (ir->ops[hi2] == IR_ADD && ir->types[hi2] == IR_64 &&
                                ((ir->a[hi2] == hsum && ir->b[hi2] == ext) || (ir->a[hi2] == ext && ir->b[hi2] == hsum)) &&
                                g->interval_ends[ext] <= g->positions[hi2] && g->interval_ends[hsum] <= g->positions[hi2]) {
                                g->carry_fused[s] = 7;
                                g->carry_fused[c] = 1;
                                g->carry_fused[ext] = 2;
                                g->carry_fused[hsum] = 5;
                                g->carry_fused[hi2] = 6;
                                used[c] = 0;
                                used[ext] = 0;
                                used[hsum] = 0;
                                u32 kept_op = ir->a[c] == s ? ir->b[c] : ir->a[c];
                                if (kept_op < n && g->interval_ends[kept_op] == g->positions[c]) g->interval_ends[kept_op] = g->positions[s];
                                // hsum's operands are actually read at hi2 (carry_fused == 6).
                                if (ir->a[hsum] < n && g->interval_ends[ir->a[hsum]] < g->positions[hi2]) g->interval_ends[ir->a[hsum]] = g->positions[hi2];
                                if (ir->b[hsum] < n && g->interval_ends[ir->b[hsum]] < g->positions[hi2]) g->interval_ends[ir->b[hsum]] = g->positions[hi2];
                                matched_adc = true;
                                k = kh2;
                            }
                        }
                    }
                }
                if (!matched_adc) {
                    g->carry_fused[s] = 7;
                    g->carry_fused[c] = 1;
                    g->carry_fused[ext] = 4;
                    used[c] = 0;
                    u32 kept_op = ir->a[c] == s ? ir->b[c] : ir->a[c];
                    if (kept_op < n && g->interval_ends[kept_op] == g->positions[c]) g->interval_ends[kept_op] = g->positions[s];
                    k = ke;
                }
            } else {
                g->carry_fused[s] = 7;
                g->carry_fused[c] = 4;
                u32 kept_op = ir->a[c] == s ? ir->b[c] : ir->a[c];
                if (kept_op < n && g->interval_ends[kept_op] == g->positions[c]) g->interval_ends[kept_op] = g->positions[s];
                k = kc;
            }
        }
    }
    // Loads read only by a following compatible comparison, integer ALU, or
    // fused mul+mul_high pair fold into its memory operand.
    if (g->release && has_loads) g->folded_loads = ARENA_PUSH_ARRAY(g->arena, u8, n + 1);
    for (u32 i = 0; i < g->order_count && g->folded_loads != NULL; i++) {
        U32_Array *list = &ir->block_instructions[g->order[i]];
        for (u32 k = 0; k + 1 < list->count; k++) {
            u32 v = list->items[k];
            u32 next = list->items[k + 1];
            if (ir->ops[v] != IR_LOAD || (ir->b2[v] & LOAD_VOLATILE)) continue;
            if (g->carry_fused != NULL && g->carry_fused[next] >= 1 && g->carry_fused[next] <= 6) continue;
            Ir_Type type = (Ir_Type)ir->types[v];
            if (ir_type_is_float(type) || type == IR_V128) continue;
            Ir_Op op = (Ir_Op)ir->ops[next];
            bool comparison = op == IR_EQUAL || op == IR_NOT_EQUAL || op == IR_LESS || op == IR_LESS_EQUAL || op == IR_GREATER || op == IR_GREATER_EQUAL;
            bool alu = (op == IR_ADD || op == IR_SUBTRACT || op == IR_AND || op == IR_OR || op == IR_XOR || op == IR_MULTIPLY) &&
                       (type == IR_U32 || type == IR_64) && (Ir_Type)ir->types[next] == type &&
                       (op != IR_SUBTRACT || ir->b[next] == v);
            if ((!comparison && !alu) || (ir->a[next] == v) == (ir->b[next] == v)) continue;
            bool agrees = true;
            if (comparison) {
                bool is_signed = ir->b2[next] != 0;
                bool signed_type = type == IR_S8 || type == IR_S16 || type == IR_S32;
                agrees = type == IR_64 || op == IR_EQUAL || op == IR_NOT_EQUAL || signed_type == is_signed;
            }
            u32 max_end = g->positions[next];
            if (op == IR_MULTIPLY && type == IR_64 && k + 2 < list->count && ir->ops[list->items[k + 2]] == IR_MULTIPLY_HIGH) {
                u32 mh = list->items[k + 2];
                if ((ir->a[mh] == ir->a[next] && ir->b[mh] == ir->b[next]) || (ir->a[mh] == ir->b[next] && ir->b[mh] == ir->a[next])) {
                    max_end = g->positions[mh];
                }
            } else if (op == IR_ADD && type == IR_64 && g->carry_fused != NULL) {
                u32 kc = next_emitted_index(ir, list, k + 1);
                if (kc < list->count && (g->carry_fused[list->items[kc]] == 1 || g->carry_fused[list->items[kc]] == 4)) {
                    max_end = g->positions[list->items[kc]];
                }
            }
            if (agrees && g->interval_ends[v] <= max_end) {
                g->folded_loads[v] = 1;
                used[v] = 0;
            }
        }
    }
    // Single-use shl by 1..3 (or mul by 2/4/8) feeding an immediately following
    // add folds into a 3-address lea [base + idx*scale].
    if (g->release && has_shift_or_mul) g->folded_shifts = ARENA_PUSH_ARRAY(g->arena, u8, n + 1);
    for (u32 i = 0; i < g->order_count && g->folded_shifts != NULL; i++) {
        U32_Array *list = &ir->block_instructions[g->order[i]];
        for (u32 k = 0; k + 1 < list->count; k++) {
            u32 v = list->items[k];
            Ir_Op vop = (Ir_Op)ir->ops[v];
            Ir_Type vtype = (Ir_Type)ir->types[v];
            if (!used[v] || (vtype != IR_64 && vtype != IR_U32)) continue;
            if (vop != IR_SHIFT_LEFT && vop != IR_MULTIPLY) continue;
            if (g->folded_loads != NULL && (g->folded_loads[ir->a[v]] || g->folded_loads[ir->b[v]])) continue;
            u8 scale = 0;
            i32 imm;
            if (vop == IR_SHIFT_LEFT && x64_immediate_of(ir, ir->b[v], &imm) && imm >= 1 && imm <= 3) {
                scale = (u8)imm;
            } else if (vop == IR_MULTIPLY && x64_immediate_of(ir, ir->b[v], &imm)) {
                if (imm == 2) scale = 1;
                else if (imm == 4) scale = 2;
                else if (imm == 8) scale = 3;
                else if (imm == 6) scale = (1 << 4) | 1;
                else if (imm == 10) scale = (2 << 4) | 1;
                else if (imm == 12) scale = (1 << 4) | 2;
                else if (imm == 18) scale = (3 << 4) | 1;
                else if (imm == 20) scale = (2 << 4) | 2;
                else if (imm == 24) scale = (1 << 4) | 3;
                else if (imm == 36) scale = (3 << 4) | 2;
                else if (imm == 40) scale = (2 << 4) | 3;
                else if (imm == 72) scale = (3 << 4) | 3;
            }
            if (scale == 0) continue;
            u32 idx = ir->a[v];
            if (idx >= n || !x64_has_location(ir, idx) || ir->ops[idx] == IR_CONSTANT || ir->ops[idx] == IR_SLOT ||
                ir->ops[idx] == IR_DATA || ir->ops[idx] == IR_PROCEDURE) continue;
            u32 nk = next_emitted_index(ir, list, k);
            if (nk >= list->count) continue;
            u32 next = list->items[nk];
            if (ir->ops[next] != IR_ADD || (Ir_Type)ir->types[next] != vtype || (g->carry_fused != NULL && g->carry_fused[next] != 0)) continue;
            if (g->folded_loads != NULL && (g->folded_loads[ir->a[next]] || g->folded_loads[ir->b[next]])) continue;
            if ((ir->a[next] == v) == (ir->b[next] == v)) continue;
            if (g->interval_ends[v] > g->positions[next]) continue;
            u32 other = ir->a[next] == v ? ir->b[next] : ir->a[next];
            if (other >= n || ir->ops[other] == IR_CONSTANT || ir->ops[other] == IR_SLOT ||
                ir->ops[other] == IR_DATA || ir->ops[other] == IR_PROCEDURE) continue;
            g->folded_shifts[v] = scale;
            used[v] = 0;
            if (g->interval_ends[idx] < g->positions[next]) g->interval_ends[idx] = g->positions[next];
        }
    }
    // Single-use bitwise AND (optionally through a widening/mask-preserving convert)
    // feeding == 0 or != 0 folds into a single x86 test instruction.
    if (g->release && has_and && has_cmp) g->folded_tests = ARENA_PUSH_ARRAY(g->arena, u8, n + 1);
    for (u32 i = 0; i < g->order_count && g->folded_tests != NULL; i++) {
        U32_Array *list = &ir->block_instructions[g->order[i]];
        for (u32 k = 0; k + 1 < list->count; k++) {
            u32 v = list->items[k];
            if (!used[v] || ir->ops[v] != IR_AND) continue;
            Ir_Type vtype = (Ir_Type)ir->types[v];
            if (ir_type_is_float(vtype) || vtype == IR_V128) continue;
            if (g->folded_loads != NULL && (g->folded_loads[ir->a[v]] || g->folded_loads[ir->b[v]])) continue;
            u32 a = ir->a[v];
            u32 b = ir->b[v];
            if (a >= n || b >= n || ir->ops[a] == IR_CONSTANT || ir->ops[a] == IR_SLOT ||
                ir->ops[a] == IR_DATA || ir->ops[a] == IR_PROCEDURE) continue;
            bool b_const = ir->ops[b] == IR_CONSTANT;
            u64 mask = b_const ? (u64)ir->constants[b] : 0;
            if (b_const) {
                bool fits_u32 = mask <= 0xFFFFFFFFULL;
                bool fits_i32 = ir->constants[b] >= (i64)-2147483647 - 1 && ir->constants[b] <= (i64)2147483647;
                if (!fits_u32 && !fits_i32) continue;
            } else if (ir->ops[b] == IR_SLOT || ir->ops[b] == IR_DATA || ir->ops[b] == IR_PROCEDURE) {
                continue;
            }
            u32 nk = next_emitted_index(ir, list, k);
            if (nk >= list->count) continue;
            u32 conv = IR_NO_VALUE;
            u32 tested = v;
            u32 nc = nk;
            u32 cand = list->items[nk];
            if (ir->ops[cand] == IR_CONVERT && ir->a[cand] == v && !ir_type_is_float((Ir_Type)ir->types[cand]) &&
                ir->types[cand] != IR_V128 && g->interval_ends[v] <= g->positions[cand]) {
                Ir_Type ctype = (Ir_Type)ir->types[cand];
                u64 cmax = ctype == IR_U8 ? 0xFFULL : ctype == IR_U16 ? 0xFFFFULL : ctype == IR_U32 ? 0xFFFFFFFFULL : ~(u64)0;
                bool ok_conv = ir_size(ctype) >= ir_size(vtype) ||
                               (b_const && (ctype == IR_U8 || ctype == IR_U16 || ctype == IR_U32) && mask <= cmax);
                if (ok_conv) {
                    conv = cand;
                    tested = conv;
                    nc = next_emitted_index(ir, list, nk);
                }
            }
            if (nc >= list->count) continue;
            u32 cmp = list->items[nc];
            if (ir->ops[cmp] != IR_EQUAL && ir->ops[cmp] != IR_NOT_EQUAL) continue;
            if (g->carry_fused != NULL && g->carry_fused[cmp] != 0) continue;
            bool match_a = ir->a[cmp] == tested && ir->ops[ir->b[cmp]] == IR_CONSTANT && ir->constants[ir->b[cmp]] == 0;
            bool match_b = ir->b[cmp] == tested && ir->ops[ir->a[cmp]] == IR_CONSTANT && ir->constants[ir->a[cmp]] == 0;
            if (!match_a && !match_b) continue;
            if (g->interval_ends[tested] > g->positions[cmp]) continue;
            g->folded_tests[v] = 1;
            used[v] = 0;
            if (conv != IR_NO_VALUE) {
                g->folded_tests[conv] = 2;
                used[conv] = 0;
            }
            if (g->interval_ends[a] < g->positions[cmp]) g->interval_ends[a] = g->positions[cmp];
            if (!b_const && g->interval_ends[b] < g->positions[cmp]) g->interval_ends[b] = g->positions[cmp];
        }
    }
    const X64_Abi *abi = x64_abi_get(g->win64);
    u8 param_arrivals_buf[16];
    u8 *param_arrivals = NULL;
    u32 param_total = 0;
    if (g->release && g->current_procedure != NO_PROCEDURE && g->program != NULL) {
        Types *types = &g->program->types;
        u32 proc_type = g->program->procedure_types[g->current_procedure];
        if (type_call_is_sysv_c(types, proc_type)) {
            u32 max_args = types->field_counts[proc_type] * 2 + 2;
            Sysv_Arg *args = ARENA_PUSH_ARRAY(scratch.arena, Sysv_Arg, max_args);
            param_total = sysv_plan_call(types, proc_type, NULL, args, NULL);
            param_arrivals = param_total <= 16 ? param_arrivals_buf : ARENA_PUSH_ARRAY_UNINITIALIZED(scratch.arena, u8, param_total + 1);
            for (u32 pi = 0; pi < param_total; pi++) {
                if (args[pi].kind == SYSV_ARG_REG) {
                    param_arrivals[pi] = args[pi].reg_class == SYSV_SSE ? (u8)(XMM0 + args[pi].reg_index) : abi->int_args[args[pi].reg_index];
                } else {
                    param_arrivals[pi] = NO_REGISTER;
                }
            }
        } else {
            u32 shift = results_in_memory(types, proc_type) ? 1 : 0;
            param_total = types->field_counts[proc_type] + shift;
            if (param_total > 0) {
                param_arrivals = param_total <= 16 ? param_arrivals_buf : ARENA_PUSH_ARRAY_UNINITIALIZED(scratch.arena, u8, param_total + 1);
                u32 integer_next = 0;
                u32 float_next = 0;
                for (u32 pi = 0; pi < param_total; pi++) {
                    bool pfloat = pi >= shift && types->kinds[types->field_types[types->field_firsts[proc_type] + pi - shift]] == KIND_FLOAT;
                    param_arrivals[pi] = NO_REGISTER;
                    if (abi->positional_args) {
                        if (pi < abi->int_arg_count) param_arrivals[pi] = pfloat ? (u8)(XMM0 + pi) : abi->int_args[pi];
                    } else if (pfloat) {
                        if (float_next < abi->float_arg_count) param_arrivals[pi] = (u8)(XMM0 + float_next++);
                    } else if (integer_next < abi->int_arg_count) {
                        param_arrivals[pi] = abi->int_args[integer_next++];
                    }
                }
            }
        }
    }
    u32 *sorted = ARENA_PUSH_ARRAY_UNINITIALIZED(scratch.arena, u32, n + 1);
    u32 sorted_count = 0;
    for (u32 v = 0; v < n; v++) {
        bool unused = g->release && !used[v];
        if (x64_has_location(ir, v) && g->interval_starts[v] != 0xFFFFFFFFu && !unused) sorted[sorted_count++] = v;
    }
    // Insertion sort by start, then by index: the same order at each build.
    for (u32 i = 1; i < sorted_count; i++) {
        u32 key = sorted[i];
        u32 j = i;
        while (j > 0 && (g->interval_starts[sorted[j - 1]] > g->interval_starts[key] ||
                         (g->interval_starts[sorted[j - 1]] == g->interval_starts[key] && sorted[j - 1] > key))) {
            sorted[j] = sorted[j - 1];
            j--;
        }
        sorted[j] = key;
    }
    u32 holder[32];
    u32 active_regs = 0;
    u32 shared_regs = 0;
    u32 shared_end[32];
    u32 sharers[32][SHARERS_MOST];
    u32 sharer_counts[32];
    if (g->release) {
        for (u32 r = 0; r < 32; r++) {
            holder[r] = IR_NO_VALUE;
            shared_end[r] = 0;
            sharer_counts[r] = 0;
        }
    }
    u32 used_reg_mask = 0;
    u32 callee_limit = g->keeps_context ? 4 : 5;
    u32 spill_offset = 0;
    bool has_spills = false;
    // Pack stack slots using live-range coloring before spilled scalar registers.
    if (has_slots) x64_allocate_slots(g, scratch.arena, position, &spill_offset);
    for (u32 i = 0; i < sorted_count; i++) {
        u32 v = sorted[i];
        u32 start = g->interval_starts[v];
        u32 end = g->interval_ends[v];
        // Free only occupied registers whose values ended, and drop expired sharers.
        u32 am = active_regs;
        while (am != 0) {
            u32 r = ctz32(am);
            am &= am - 1;
            if (g->interval_ends[holder[r]] <= start) {
                holder[r] = IR_NO_VALUE;
                active_regs &= ~(1u << r);
            }
        }
        if (shared_regs != 0) {
            u32 sm = shared_regs;
            while (sm != 0) {
                u32 r = ctz32(sm);
                sm &= sm - 1;
                u32 kept = 0;
                for (u32 s = 0; s < sharer_counts[r]; s++) {
                    if (g->interval_ends[sharers[r][s]] > start) sharers[r][kept++] = sharers[r][s];
                }
                sharer_counts[r] = kept;
                if (kept == 0) shared_regs &= ~(1u << r);
            }
        }
        bool crosses = false;
        for (u32 k = 0; k < call_count && !crosses && !g->release; k++) {
            if (calls[k] > start && calls[k] < end) crosses = true;
        }
        bool saved_across = false;
        if (g->release && call_costs != NULL) {
            crosses = call_costs[v] > 0;
            saved_across = crosses && call_costs[v] < weights[v] && ir->types[v] != IR_V128;
        }
        u8 allowed[32];
        u32 allowed_count = 0;
        bool is_vector = ir->types[v] == IR_V128;
        bool is_float = ir_type_is_float((Ir_Type)ir->types[v]) || is_vector;
        if (is_float && (!crosses || saved_across)) {
            for (u8 k = 8; k < 16; k++) allowed[allowed_count++] = (u8)(XMM0 + k);
        }
        bool touched = false;
        for (u32 k = 0; k < call_count && !touched; k++) {
            if (calls[k] >= start && calls[k] <= end) touched = true;
        }
        if (is_float && !touched && ir->ops[v] != IR_PARAMETER) {
            for (u8 k = 2; k < 8; k++) allowed[allowed_count++] = (u8)(XMM0 + k);
        }
        if (is_float) crosses = true;
        bool phi_prefers_callee = false;
        if (g->release && call_costs != NULL && !crosses && !is_float && ir->ops[v] == IR_PHI) {
            u32 operands = ir->c[v];
            for (u32 o = 0; o < ir->extra.items[operands] && !phi_prefers_callee; o++) {
                u32 x = ir->extra.items[operands + 1 + o];
                if (x < n && call_costs[x] > 0) phi_prefers_callee = true;
            }
        }
        if (phi_prefers_callee) {
            for (u32 k = 0; k < callee_limit; k++) allowed[allowed_count++] = x64_callee_saved[k];
        }
        if (!crosses) {
            for (u32 k = 0; k < 4; k++) allowed[allowed_count++] = x64_caller_saved[k];
        }
        bool r10_free = g->release && !crosses && !writes_conflict(ir, r10_writes, r10_write_blocks, r10_write_count, v, start, end, live_in, live_out, words);
        if (r10_free) allowed[allowed_count++] = R10;
        bool r11_free = g->release && !crosses && !is_float && !writes_conflict(ir, r11_writes, r11_write_blocks, r11_write_count, v, start, end, live_in, live_out, words);
        if (r11_free) allowed[allowed_count++] = R11;
        bool rdx_free = g->release && !crosses && !is_float && !writes_conflict(ir, rdx_writes, rdx_write_blocks, rdx_write_count, v, start, end, live_in, live_out, words);
        if (rdx_free) allowed[allowed_count++] = RDX;
        if (!phi_prefers_callee) {
            for (u32 k = 0; k < callee_limit && !is_float; k++) allowed[allowed_count++] = x64_callee_saved[k];
        }
        if (crosses && saved_across && !is_float) {
            for (u32 k = 0; k < 4; k++) allowed[allowed_count++] = x64_caller_saved[k];
        }
        u8 chosen = NO_REGISTER;
        bool shares = false;
        if (g->release) {
            u8 hint = register_hint(g, v, phi_users, param_arrivals, param_total);
            // When a value crosses calls (or a phi feeds a call-crossing loop
            // value and has no already-allocated parent phi), never let a
            // caller-saved hint preempt a free callee-saved register.
            bool hint_caller = hint == RSI || hint == RDI || hint == R8 || hint == R9 || hint == R10 || hint == R11 || hint == RDX;
            u32 phi_u = phi_users != NULL ? phi_users[v] : IR_NO_VALUE;
            bool phi_override = phi_prefers_callee && (phi_u == IR_NO_VALUE || g->locations[phi_u].reg == NO_REGISTER);
            bool free_callee = false;
            for (u32 k = 0; k < callee_limit && (crosses || phi_override) && !is_float && hint_caller && !free_callee; k++) {
                u8 r = x64_callee_saved[k];
                if ((active_regs & (1u << r)) == 0 && shared_end[r] <= start) free_callee = true;
            }
            if (free_callee) hint = NO_REGISTER;
            for (u32 k = 0; k < allowed_count && chosen == NO_REGISTER; k++) {
                if (allowed[k] != hint) continue;
                bool fits = true;
                for (u32 s = 0; s < sharer_counts[hint] && fits; s++) {
                    u32 sharer = sharers[hint][s];
                    if (g->interval_ends[sharer] > start) fits = registers_coalesce(g, v, sharer, hint, live_in, live_out, words, call_costs);
                }
                if (!fits) continue;
                if ((active_regs & (1u << hint)) == 0) {
                    chosen = hint;
                } else if (sharer_counts[hint] < SHARERS_MOST && (has_hole_covering(g, holder[hint], start, end) ||
                           register_shared(g, v, holder[hint], hint, live_out, words, call_costs) ||
                           registers_coalesce(g, v, holder[hint], hint, live_in, live_out, words, call_costs))) {
                    chosen = hint;
                    shares = true;
                    g->lenders[holder[hint]] = 1;
                    g->lenders[v] = 1;
                }
                if (chosen != NO_REGISTER && sharer_counts[hint] > 0) {
                    for (u32 s = 0; s < sharer_counts[hint]; s++) g->lenders[sharers[hint][s]] = 1;
                    g->lenders[v] = 1;
                }
            }
        }
        if (g->release) {
            u8 avoided = NO_REGISTER;
            if ((ir->ops[v] == IR_SUBTRACT || ir->ops[v] == IR_DIVIDE) && ir->b[v] != IR_NO_VALUE && x64_has_location(ir, ir->b[v]) &&
                ir->a[v] != ir->b[v]) {
                avoided = g->locations[ir->b[v]].reg;
            }
            for (u32 k = 0; k < allowed_count && chosen == NO_REGISTER; k++) {
                u8 r = allowed[k];
                if ((active_regs & (1u << r)) == 0 && shared_end[r] <= start && r != avoided) chosen = r;
            }
            for (u32 k = 0; k < allowed_count && chosen == NO_REGISTER; k++) {
                u8 r = allowed[k];
                if ((active_regs & (1u << r)) == 0 && shared_end[r] <= start) chosen = r;
            }
        } else {
            for (u32 k = 0; k < allowed_count && chosen == NO_REGISTER; k++) {
                u8 r = allowed[k];
                if ((active_regs & (1u << r)) == 0) chosen = r;
            }
        }
        if (chosen == NO_REGISTER && g->release) {
            if (weights == NULL) {
                weights = spill_weights(g, depth, scratch.arena);
                for (u32 wv = 0; wv < n; wv++) {
                    u32 wa = ir->a[wv];
                    if (ir->ops[wv] == IR_CONVERT && wa < n && ir->ops[wa] == IR_CONSTANT && ir->types[wa] == ir->types[wv]) weights[wv] = 1;
                }
            }
            u32 victim = IR_NO_VALUE;
            u8 victim_register = NO_REGISTER;
            for (u32 k = 0; k < allowed_count; k++) {
                u8 r = allowed[k];
                if ((active_regs & (1u << r)) == 0 || shared_end[r] > start) continue;
                u32 h = holder[r];
                bool lighter = victim == IR_NO_VALUE || weights[h] < weights[victim] ||
                               (weights[h] == weights[victim] && (g->interval_ends[h] > g->interval_ends[victim] ||
                                                                 (g->interval_ends[h] == g->interval_ends[victim] && h > victim)));
                if (lighter) {
                    victim = h;
                    victim_register = r;
                }
            }
            u32 hole_holder = IR_NO_VALUE;
            u32 hole_loop = IR_NO_VALUE;
            u8 hole_register = NO_REGISTER;
            u64 hole_best = 0;
            for (u32 k = 0; k < allowed_count && loops.count > 0; k++) {
                u8 r = allowed[k];
                if ((active_regs & (1u << r)) == 0 || shared_end[r] > start) continue;
                u32 h = holder[r];
                if (ir->types[h] == IR_V128) continue;
                u32 loop = hole_loop_find(g, &loops, words, h, start, end);
                if (loop == IR_NO_VALUE) continue;
                u64 cost = hole_cost(g, cfg, &loops, loop, h, live_in, words, depth);
                if (hole_holder == IR_NO_VALUE || cost < hole_best) {
                    hole_holder = h;
                    hole_loop = loop;
                    hole_register = r;
                    hole_best = cost;
                }
            }
            bool evicts = victim != IR_NO_VALUE && weights[victim] < weights[v];
            if (hole_holder != IR_NO_VALUE && hole_best < weights[v] && (!evicts || hole_best <= weights[victim])) {
                if (hole_of(g, hole_holder, hole_loop) == IR_NO_VALUE) {
                    u32 hole = g->holes.count;
                    u32_array_push(g->arena, &g->holes, loops.starts[hole_loop]);
                    u32_array_push(g->arena, &g->holes, loops.ends[hole_loop]);
                    u32_array_push(g->arena, &g->holes, g->hole_firsts[hole_holder]);
                    u32_array_push(g->arena, &g->holes, hole_loop);
                    g->hole_firsts[hole_holder] = hole;
                }
                chosen = hole_register;
                shares = true;
            } else if (evicts) {
                bool victim_vector = ir->types[victim] == IR_V128;
                g->locations[victim].reg = NO_REGISTER;
                if (g->release && !victim_vector) {
                    g->locations[victim].offset = -1;
                } else {
                    spill_offset += victim_vector ? 16 : 8;
                    g->locations[victim].offset = -(i32)spill_offset;
                }
                has_spills = true;
                holder[victim_register] = IR_NO_VALUE;
                active_regs &= ~(1u << victim_register);
                chosen = victim_register;
            }
        }
        if (chosen != NO_REGISTER) {
            if (shares) {
                if (end > shared_end[chosen]) shared_end[chosen] = end;
                u32 kept = 0;
                for (u32 s = 0; s < sharer_counts[chosen]; s++) {
                    if (g->interval_ends[sharers[chosen][s]] > start) sharers[chosen][kept++] = sharers[chosen][s];
                }
                sharer_counts[chosen] = kept;
                if (kept < SHARERS_MOST) sharers[chosen][sharer_counts[chosen]++] = v;
                if (sharer_counts[chosen] > 0) shared_regs |= (1u << chosen);
            } else {
                holder[chosen] = v;
                active_regs |= (1u << chosen);
            }
            g->locations[v].reg = chosen;
            used_reg_mask |= (1u << chosen);
        } else if (g->release && !is_vector) {
            g->locations[v].offset = -1;
            has_spills = true;
        } else {
            spill_offset += is_vector ? 16 : 8;
            g->locations[v].offset = -(i32)spill_offset;
            has_spills = true;
        }
    }
    // An integer call result (or fused 64-bit mul low result) consumed only by
    // the immediately following store or register ALU op stays in rax.
    for (u32 i = 0; i < g->order_count && g->release && (call_count > 0 || has_mul64); i++) {
        U32_Array *list = &ir->block_instructions[g->order[i]];
        for (u32 k = 0; k + 1 < list->count; k++) {
            u32 v = list->items[k];
            bool is_call_res = ir->ops[v] == IR_CALL && ir->types[v] != IR_VOID && !ir_type_is_float((Ir_Type)ir->types[v]) && ir->types[v] != IR_V128 &&
                               (g->crossing_count == NULL || g->crossing_count[v] == 0);
            bool is_fused_mul = ir->ops[v] == IR_MULTIPLY && ir->types[v] == IR_64 && k + 2 < list->count &&
                                ir->ops[list->items[k + 1]] == IR_MULTIPLY_HIGH &&
                                ((ir->a[list->items[k + 1]] == ir->a[v] && ir->b[list->items[k + 1]] == ir->b[v]) ||
                                 (ir->a[list->items[k + 1]] == ir->b[v] && ir->b[list->items[k + 1]] == ir->a[v])) &&
                                g->locations[v].reg != RDX && g->locations[list->items[k + 1]].reg != RAX;
            if (!is_call_res && !is_fused_mul) continue;
            if (g->locations[v].reg == NO_REGISTER || (g->hole_firsts != NULL && g->hole_firsts[v] != IR_NO_VALUE) || g->lenders[v]) continue;
            u32 next = list->items[is_fused_mul ? k + 2 : k + 1];
            if (g->interval_ends[v] > g->positions[next] || (g->carry_fused != NULL && g->carry_fused[next] >= 1 && g->carry_fused[next] <= 6)) continue;
            if ((g->folded_shifts != NULL && g->folded_shifts[v]) || (g->folded_tests != NULL && g->folded_tests[v])) continue;
            Ir_Op nop = (Ir_Op)ir->ops[next];
            bool keep_rax = false;
            if (nop == IR_STORE && ir->b[next] == v && ir->a[next] != v && ir->c[next] == IR_NO_VALUE) {
                u32 base = ir->a[next];
                keep_rax = ir->ops[base] == IR_SLOT || (g->locations[base].reg != NO_REGISTER && g->locations[base].reg != RAX);
            } else if ((nop == IR_ADD || nop == IR_SUBTRACT || nop == IR_AND || nop == IR_OR || nop == IR_XOR) &&
                       !ir_type_is_float((Ir_Type)ir->types[next]) && ir->types[next] != IR_V128 &&
                       g->locations[next].reg != NO_REGISTER && g->locations[next].reg != RAX &&
                       (g->folded_loads == NULL || (!g->folded_loads[ir->a[next]] && !g->folded_loads[ir->b[next]])) &&
                       (g->folded_shifts == NULL || (!g->folded_shifts[ir->a[next]] && !g->folded_shifts[ir->b[next]])) &&
                       (ir->a[next] == v) != (ir->b[next] == v)) {
                u32 other = ir->a[next] == v ? ir->b[next] : ir->a[next];
                keep_rax = ir->ops[other] == IR_CONSTANT || (g->locations[other].reg != NO_REGISTER && g->locations[other].reg != RAX);
            }
            if (keep_rax) g->locations[v].reg = RAX;
        }
    }
    // A spilled integer temporary whose sole remaining use is the very next
    // ALU/rotate/shift/unary instruction stays in rax instead of storing to
    // the frame and immediately stalling on a store-forwarding reload.
    for (u32 i = 0; i < g->order_count && g->release && has_spills; i++) {
        U32_Array *list = &ir->block_instructions[g->order[i]];
        for (u32 k = 0; k + 1 < list->count; k++) {
            u32 v = list->items[k];
            Ir_Op vop = (Ir_Op)ir->ops[v];
            if (ir->types[v] == IR_VOID || ir_type_is_float((Ir_Type)ir->types[v]) || ir->types[v] == IR_V128) continue;
            if (g->locations[v].reg != NO_REGISTER || g->locations[v].offset == 0) continue;
            if ((g->hole_firsts != NULL && g->hole_firsts[v] != IR_NO_VALUE) || g->lenders[v] ||
                (g->folded_loads != NULL && g->folded_loads[v]) ||
                (g->folded_shifts != NULL && g->folded_shifts[v]) ||
                (g->folded_tests != NULL && g->folded_tests[v]) ||
                (g->carry_fused != NULL && g->carry_fused[v] >= 1 && g->carry_fused[v] <= 6)) continue;
            bool eligible = vop == IR_ADD || vop == IR_SUBTRACT || vop == IR_MULTIPLY || vop == IR_AND || vop == IR_OR ||
                            vop == IR_XOR || vop == IR_SHIFT_LEFT || vop == IR_SHIFT_RIGHT || vop == IR_ROTATE ||
                            vop == IR_NEGATE || vop == IR_NOT || vop == IR_CONVERT || vop == IR_BYTE_SWAP ||
                            vop == IR_CLZ || vop == IR_CTZ || vop == IR_LOAD;
            if (!eligible) continue;
            // Skip zero-code IR definitions (constants/slots/nops) between v and its immediate consumer.
            u32 nk = k + 1;
            while (nk < list->count) {
                Ir_Op skip_op = (Ir_Op)ir->ops[list->items[nk]];
                if (skip_op == IR_NOP || skip_op == IR_CONSTANT || skip_op == IR_SLOT || skip_op == IR_SLOT_END || skip_op == IR_DATA || skip_op == IR_PROCEDURE) nk++;
                else break;
            }
            if (nk >= list->count) continue;
            u32 next = list->items[nk];
            if ((g->carry_fused != NULL && g->carry_fused[next] >= 1 && g->carry_fused[next] <= 6) ||
                (g->folded_shifts != NULL && g->folded_shifts[next]) ||
                (g->folded_tests != NULL && g->folded_tests[next]) ||
                g->interval_ends[v] > g->positions[next]) continue;
            Ir_Op nop = (Ir_Op)ir->ops[next];
            bool keep_rax = false;
            if ((nop == IR_ROTATE || nop == IR_NEGATE || nop == IR_NOT || nop == IR_BYTE_SWAP) && ir->a[next] == v) {
                keep_rax = !ir_type_is_float((Ir_Type)ir->types[next]);
            } else if (nop == IR_CONVERT && ir->a[next] == v && !ir_type_is_float((Ir_Type)ir->types[next])) {
                keep_rax = true;
            } else if ((nop == IR_SHIFT_LEFT || nop == IR_SHIFT_RIGHT) && ir->a[next] == v && ir->b[next] != v) {
                keep_rax = true;
            } else if ((nop == IR_ADD || nop == IR_SUBTRACT || nop == IR_AND || nop == IR_OR || nop == IR_XOR || nop == IR_MULTIPLY) &&
                       !ir_type_is_float((Ir_Type)ir->types[next]) && ir->types[next] != IR_V128 &&
                       (g->folded_loads == NULL || (!g->folded_loads[ir->a[next]] && !g->folded_loads[ir->b[next]])) &&
                       (g->folded_shifts == NULL || (!g->folded_shifts[ir->a[next]] && !g->folded_shifts[ir->b[next]])) &&
                       (ir->a[next] == v) != (ir->b[next] == v)) {
                bool next_mul_fused = nop == IR_MULTIPLY && nk + 1 < list->count && ir->ops[list->items[nk + 1]] == IR_MULTIPLY_HIGH;
                if (!next_mul_fused) keep_rax = true;
            } else if (nop == IR_STORE && ir->b[next] == v && ir->a[next] != v && ir->c[next] == IR_NO_VALUE) {
                u32 base = ir->a[next];
                keep_rax = ir->ops[base] == IR_SLOT || (g->locations[base].reg != NO_REGISTER && g->locations[base].reg != RAX);
            }
            if (keep_rax) {
                g->locations[v].reg = RAX;
                g->locations[v].offset = 0;
            }
        }
    }
    // A spilled integer binary temporary whose sole remaining use is two emitted
    // instructions away (with a single rcx-preserving instruction in between,
    // such as a constant rotate) stays in rcx instead of spilling and stalling.
    for (u32 i = 0; i < g->order_count && g->release && has_spills; i++) {
        U32_Array *list = &ir->block_instructions[g->order[i]];
        u32 rcx_busy_until = 0;
        for (u32 k = 0; k + 2 < list->count; k++) {
            u32 v = list->items[k];
            if (g->positions[v] < rcx_busy_until) continue;
            Ir_Op vop = (Ir_Op)ir->ops[v];
            if (ir->types[v] == IR_VOID || ir_type_is_float((Ir_Type)ir->types[v]) || ir->types[v] == IR_V128) continue;
            if (g->locations[v].reg != NO_REGISTER || g->locations[v].offset != -1) continue;
            if ((g->hole_firsts != NULL && g->hole_firsts[v] != IR_NO_VALUE) || g->lenders[v] ||
                (g->folded_loads != NULL && g->folded_loads[v]) ||
                (g->folded_shifts != NULL && g->folded_shifts[v]) ||
                (g->folded_tests != NULL && g->folded_tests[v]) ||
                (g->carry_fused != NULL && g->carry_fused[v] >= 1 && g->carry_fused[v] <= 6)) continue;
            bool v_bin = vop == IR_ADD || vop == IR_SUBTRACT || vop == IR_AND || vop == IR_OR || vop == IR_XOR || vop == IR_MULTIPLY;
            if (!v_bin ||
                (g->folded_loads != NULL && (g->folded_loads[ir->a[v]] || g->folded_loads[ir->b[v]])) ||
                (g->folded_shifts != NULL && (g->folded_shifts[ir->a[v]] || g->folded_shifts[ir->b[v]]))) continue;
            if (!rcx_safe_operand(g, ir->a[v]) || !rcx_safe_operand(g, ir->b[v])) continue;
            u32 nk = k + 1;
            while (nk < list->count) {
                Ir_Op skip_op = (Ir_Op)ir->ops[list->items[nk]];
                if (skip_op == IR_NOP || skip_op == IR_CONSTANT || skip_op == IR_SLOT || skip_op == IR_SLOT_END || skip_op == IR_DATA || skip_op == IR_PROCEDURE) nk++;
                else break;
            }
            if (nk >= list->count) continue;
            u32 mid = list->items[nk];
            if (g->locations[mid].reg == RCX ||
                (g->carry_fused != NULL && g->carry_fused[mid] >= 1 && g->carry_fused[mid] <= 6) ||
                (g->folded_shifts != NULL && g->folded_shifts[mid]) ||
                (g->folded_tests != NULL && g->folded_tests[mid])) continue;
            Ir_Op mop = (Ir_Op)ir->ops[mid];
            bool mid_safe = false;
            if ((mop == IR_ROTATE || mop == IR_NEGATE || mop == IR_NOT || mop == IR_BYTE_SWAP) && !ir_type_is_float((Ir_Type)ir->types[mid])) {
                mid_safe = true;
            } else if ((mop == IR_SHIFT_LEFT || mop == IR_SHIFT_RIGHT) && !ir_type_is_float((Ir_Type)ir->types[mid])) {
                i32 shift_imm;
                mid_safe = x64_immediate_of(ir, ir->b[mid], &shift_imm) && shift_imm >= 0 && (u32)shift_imm < ir->c[mid];
            } else if (mop == IR_LOAD && !ir_type_is_float((Ir_Type)ir->types[mid]) && ir->types[mid] != IR_V128) {
                mid_safe = true;
            }
            if (!mid_safe) continue;
            u32 nk2 = nk + 1;
            while (nk2 < list->count) {
                Ir_Op skip_op = (Ir_Op)ir->ops[list->items[nk2]];
                if (skip_op == IR_NOP || skip_op == IR_CONSTANT || skip_op == IR_SLOT || skip_op == IR_SLOT_END || skip_op == IR_DATA || skip_op == IR_PROCEDURE) nk2++;
                else break;
            }
            if (nk2 >= list->count) continue;
            u32 next2 = list->items[nk2];
            if ((g->carry_fused != NULL && g->carry_fused[next2] >= 1 && g->carry_fused[next2] <= 6) ||
                (g->folded_shifts != NULL && g->folded_shifts[next2]) ||
                (g->folded_tests != NULL && g->folded_tests[next2]) ||
                g->interval_ends[v] > g->positions[next2]) continue;
            Ir_Op n2op = (Ir_Op)ir->ops[next2];
            bool n2_comm = n2op == IR_ADD || n2op == IR_AND || n2op == IR_OR || n2op == IR_XOR || n2op == IR_MULTIPLY;
            if (!n2_comm || ir_type_is_float((Ir_Type)ir->types[next2]) || ir->types[next2] == IR_V128) continue;
            if (g->locations[next2].reg == RCX ||
                (g->folded_loads != NULL && (g->folded_loads[ir->a[next2]] || g->folded_loads[ir->b[next2]])) ||
                (g->folded_shifts != NULL && (g->folded_shifts[ir->a[next2]] || g->folded_shifts[ir->b[next2]]))) continue;
            if ((ir->a[next2] == v) == (ir->b[next2] == v)) continue;
            bool n2_mul_fused = n2op == IR_MULTIPLY && nk2 + 1 < list->count && ir->ops[list->items[nk2 + 1]] == IR_MULTIPLY_HIGH;
            u32 other = ir->a[next2] == v ? ir->b[next2] : ir->a[next2];
            if (!n2_mul_fused && rcx_safe_operand(g, other)) {
                g->locations[v].reg = RCX;
                g->locations[v].offset = 0;
                rcx_busy_until = g->positions[next2];
            }
        }
    }
    // Coalesce stack slots of non-interfering spilled values along phi and
    // two-operand chains to eliminate back-edge memory-to-memory copies.
    if (g->release && has_spills) {
        u32 *val_slot = ARENA_PUSH_ARRAY_UNINITIALIZED(scratch.arena, u32, n + 1);
        u32 *slot_head = ARENA_PUSH_ARRAY_UNINITIALIZED(scratch.arena, u32, sorted_count + 1);
        u32 *slot_next = ARENA_PUSH_ARRAY_UNINITIALIZED(scratch.arena, u32, n + 1);
        i32 *slot_offsets = ARENA_PUSH_ARRAY_UNINITIALIZED(scratch.arena, i32, sorted_count + 1);
        for (u32 v = 0; v < n; v++) {
            val_slot[v] = IR_NO_VALUE;
            slot_next[v] = IR_NO_VALUE;
        }
        u32 slot_count = 0;
        for (u32 i = 0; i < sorted_count; i++) {
            u32 v = sorted[i];
            if (g->locations[v].reg != NO_REGISTER || g->locations[v].offset != -1) continue;
            u32 chosen_slot = IR_NO_VALUE;
            u32 phi = phi_users != NULL ? phi_users[v] : IR_NO_VALUE;
            if (phi != IR_NO_VALUE && val_slot[phi] != IR_NO_VALUE &&
                slot_compatible(g, v, val_slot[phi], slot_head, slot_next, live_in, live_out, words)) {
                chosen_slot = val_slot[phi];
            }
            if (chosen_slot == IR_NO_VALUE && ir->ops[v] == IR_PHI) {
                u32 op_list = ir->c[v];
                u32 op_count = ir->extra.items[op_list];
                for (u32 o = 0; o < op_count && chosen_slot == IR_NO_VALUE; o++) {
                    u32 x = ir->extra.items[op_list + 1 + o];
                    if (x < n && val_slot[x] != IR_NO_VALUE &&
                        slot_compatible(g, v, val_slot[x], slot_head, slot_next, live_in, live_out, words)) {
                        chosen_slot = val_slot[x];
                    }
                }
            }
            if (chosen_slot == IR_NO_VALUE) {
                Ir_Op op = (Ir_Op)ir->ops[v];
                bool two_op = op == IR_ADD || op == IR_SUBTRACT || op == IR_AND || op == IR_OR || op == IR_XOR ||
                              op == IR_MULTIPLY || op == IR_ROTATE || op == IR_SHIFT_LEFT || op == IR_SHIFT_RIGHT ||
                              op == IR_NEGATE || op == IR_NOT || op == IR_CONVERT;
                if (two_op && ir->a[v] < n && val_slot[ir->a[v]] != IR_NO_VALUE &&
                    slot_compatible(g, v, val_slot[ir->a[v]], slot_head, slot_next, live_in, live_out, words)) {
                    chosen_slot = val_slot[ir->a[v]];
                }
            }
            if (chosen_slot == IR_NO_VALUE) {
                chosen_slot = slot_count++;
                spill_offset += 8;
                slot_offsets[chosen_slot] = -(i32)spill_offset;
                slot_head[chosen_slot] = IR_NO_VALUE;
            }
            val_slot[v] = chosen_slot;
            slot_next[v] = slot_head[chosen_slot];
            slot_head[chosen_slot] = v;
            g->locations[v].offset = slot_offsets[chosen_slot];
        }
    }
    g->saved_count = 0;
    for (u32 k = 0; k < 5; k++) {
        if (used_reg_mask & (1u << x64_callee_saved[k])) g->saved[g->saved_count++] = x64_callee_saved[k];
    }
    if (g->win64) {
        g->saved[g->saved_count++] = RSI;
        g->saved[g->saved_count++] = RDI;
        if (g->keeps_context) g->saved[g->saved_count++] = R15;
    }
    u8 *hole_needs_slot = NULL;
    if (g->release && g->holes.count > 0) {
        u32 blocks = ir->block_count;
        g->hole_def_store = ARENA_PUSH_ARRAY(g->arena, u8, n + 1);
        g->hole_save_firsts = ARENA_PUSH_ARRAY(g->arena, u32, blocks + 1);
        g->hole_save_counts = ARENA_PUSH_ARRAY(g->arena, u32, blocks + 1);
        g->hole_load_firsts = ARENA_PUSH_ARRAY(g->arena, u32, blocks + 1);
        g->hole_load_counts = ARENA_PUSH_ARRAY(g->arena, u32, blocks + 1);
        hole_needs_slot = ARENA_PUSH_ARRAY(scratch.arena, u8, n + 1);
        U32_Array load_pairs = {0};
        U32_Array save_pairs = {0};
        for (u32 v = 0; v < n; v++) {
            if (g->locations[v].reg == NO_REGISTER || g->hole_firsts[v] == IR_NO_VALUE) continue;
            bool all_preheader = true;
            bool any_load = false;
            u32 save_start = save_pairs.count;
            for (u32 h = g->hole_firsts[v]; h != IR_NO_VALUE; h = g->holes.items[h + HOLE_NEXT]) {
                u32 loop = g->holes.items[h + HOLE_LOOP];
                bool hole_loaded = false;
                for (u32 e = 0; e < loops.exit_counts[loop]; e++) {
                    u32 exit = loops.exits.items[loops.exit_firsts[loop] + e];
                    if (!bit_get(live_in + (u64)words * exit, v) || x64_in_hole(g, v, g->block_starts[exit])) continue;
                    u32_array_push(scratch.arena, &load_pairs, exit);
                    u32_array_push(scratch.arena, &load_pairs, v);
                    g->hole_load_counts[exit]++;
                    hole_loaded = true;
                    any_load = true;
                }
                if (hole_loaded) {
                    u32 preheader = loops.preheaders[loop];
                    bool can_preheader = preheader != NO_BLOCK &&
                                         (depth[preheader] < depth[ir->blocks[v]] || ir->ops[v] == IR_PHI) &&
                                         bit_get(live_out + (u64)words * preheader, v) &&
                                         !x64_in_hole(g, v, g->block_ends[preheader]) &&
                                         preheader_dominates_exits(cfg, &loops, loop, v, live_in, words);
                    if (can_preheader) {
                        u32_array_push(scratch.arena, &save_pairs, preheader);
                        u32_array_push(scratch.arena, &save_pairs, v);
                    } else {
                        all_preheader = false;
                    }
                }
            }
            if (any_load) {
                hole_needs_slot[v] = 1;
                if (!all_preheader) {
                    // Definition store covers every hole; drop redundant preheader saves.
                    save_pairs.count = save_start;
                    g->hole_def_store[v] = 1;
                } else {
                    for (u32 si = save_start; si + 1 < save_pairs.count; si += 2) {
                        g->hole_save_counts[save_pairs.items[si]]++;
                    }
                }
            }
        }
        u32 at = 0;
        for (u32 b = 0; b < blocks; b++) {
            g->hole_load_firsts[b] = at;
            at += g->hole_load_counts[b];
        }
        g->hole_loads = (U32_Array){0};
        for (u32 i = 0; i < at; i++) u32_array_push(g->arena, &g->hole_loads, 0);
        u32 *fill = ARENA_PUSH_ARRAY(scratch.arena, u32, blocks + 1);
        for (u32 i = 0; i + 1 < load_pairs.count; i += 2) {
            u32 exit = load_pairs.items[i];
            g->hole_loads.items[g->hole_load_firsts[exit] + fill[exit]++] = load_pairs.items[i + 1];
        }
        u32 sat = 0;
        for (u32 b = 0; b < blocks; b++) {
            g->hole_save_firsts[b] = sat;
            sat += g->hole_save_counts[b];
        }
        g->hole_saves = (U32_Array){0};
        for (u32 i = 0; i < sat; i++) u32_array_push(g->arena, &g->hole_saves, 0);
        u32 *sfill = ARENA_PUSH_ARRAY(scratch.arena, u32, blocks + 1);
        for (u32 i = 0; i + 1 < save_pairs.count; i += 2) {
            u32 pre = save_pairs.items[i];
            g->hole_saves.items[g->hole_save_firsts[pre] + sfill[pre]++] = save_pairs.items[i + 1];
        }
    }
    if (g->release && (call_costs != NULL || hole_needs_slot != NULL)) {
        for (u32 v = 0; v < n; v++) {
            u8 reg = g->locations[v].reg;
            bool caller_saved_register = reg == RSI || reg == RDI || reg == R8 || reg == R9 || x64_is_xmm(reg);
            bool split = reg != NO_REGISTER && hole_needs_slot != NULL && hole_needs_slot[v] != 0;
            if ((caller_saved_register && call_costs != NULL && call_costs[v] > 0) || split) {
                spill_offset += 8;
                g->locations[v].offset = -(i32)spill_offset;
            }
        }
    }
    if (g->saved_count > 0 && spill_offset > 0) {
        for (u32 v = 0; v < n; v++) {
            if (g->locations[v].offset != 0) g->locations[v].offset -= (i32)(8 * g->saved_count);
        }
    }
    g->vector_scratch = 0;
    if (has_v128) {
        spill_offset += 16;
        g->vector_scratch = -(i32)(spill_offset + 8 * g->saved_count);
    }
    if (abi->xmm_callee_count > 0) {
        spill_offset += 16 * abi->xmm_callee_count;
        g->xmm_save = -(i32)(spill_offset + 8 * g->saved_count);
    }
    u32 frame = spill_offset;
    if ((frame + 8 * g->saved_count) % 16 != 0) frame += 8;
    g->frame_size = frame;
    scratch_end(scratch);
}
