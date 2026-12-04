// Shared CFG analysis: reverse postorder, Cooper-Harvey-Kennedy dominators,
// and natural loops (headers, member bitsets, nesting depths, cyclic blocks).
#include "ir.h"

static u32 cfg_intersect(const Ir_Cfg *cfg, u32 a, u32 b) {
    while (a != b) {
        while (cfg->rpo[a] > cfg->rpo[b]) a = cfg->idom[a];
        while (cfg->rpo[b] > cfg->rpo[a]) b = cfg->idom[b];
    }
    return a;
}

bool ir_cfg_dominates(const Ir_Cfg *cfg, u32 a, u32 b) {
    while (b != a && b != IR_NO_VALUE && cfg->rpo[b] > cfg->rpo[a]) b = cfg->idom[b];
    return b == a;
}

bool ir_cfg_in_loop(const Ir_Cfg *cfg, u32 loop, u32 block) {
    bool result = false;
    if (loop < cfg->loop_count && block < cfg->block_count) {
        const u64 *bits = cfg->loop_members + (u64)loop * cfg->block_words;
        result = ((bits[block >> 6] >> (block & 63)) & 1) != 0;
    }
    return result;
}

void ir_cfg_compute(Ir *ir, Arena *arena, Ir_Cfg *out) {
    u32 blocks = ir->block_count;
    u32 block_words = (blocks + 63) / 64;
    if (block_words == 0) block_words = 1;
    out->block_count = blocks;
    out->order = ARENA_PUSH_ARRAY_UNINITIALIZED(arena, u32, blocks + 1);
    out->rpo = ARENA_PUSH_ARRAY_UNINITIALIZED(arena, u32, blocks + 1);
    out->idom = ARENA_PUSH_ARRAY_UNINITIALIZED(arena, u32, blocks + 1);
    out->count = 0;
    out->loop_count = 0;
    out->loop_headers = NULL;
    out->loop_outside = NULL;
    out->loop_outside_count = NULL;
    out->loop_members = NULL;
    out->block_words = block_words;
    out->block_depths = ARENA_PUSH_ARRAY(arena, u32, blocks + 1);
    out->block_cyclic = ARENA_PUSH_ARRAY(arena, u8, blocks + 1);
    if (blocks == 1) {
        u32 targets[2];
        if (ir_successors(ir, 0, targets) == 0) {
            out->order[0] = 0;
            out->rpo[0] = 0;
            out->idom[0] = 0;
            out->count = 1;
            return;
        }
    }
    for (u32 b = 0; b < blocks; b++) {
        out->rpo[b] = IR_NO_VALUE;
        out->idom[b] = IR_NO_VALUE;
    }
    if (blocks > 0) {
        Temp scratch = scratch_begin(&arena, 1);
        u32 *post = ARENA_PUSH_ARRAY_UNINITIALIZED(scratch.arena, u32, blocks + 1);
        u32 post_count = 0;
        u8 *seen = ARENA_PUSH_ARRAY(scratch.arena, u8, blocks + 1);
        u32 *stack = ARENA_PUSH_ARRAY_UNINITIALIZED(scratch.arena, u32, blocks + 1);
        u8 *step = ARENA_PUSH_ARRAY_UNINITIALIZED(scratch.arena, u8, blocks + 1);
        u32 depth = 0;
        seen[0] = 1;
        stack[depth] = 0;
        step[depth] = 0;
        depth++;
        while (depth > 0) {
            u32 b = stack[depth - 1];
            u32 targets[2];
            u32 target_count = ir_successors(ir, b, targets);
            if (step[depth - 1] < target_count) {
                u32 target = targets[step[depth - 1]++];
                if (target < blocks && !seen[target]) {
                    seen[target] = 1;
                    stack[depth] = target;
                    step[depth] = 0;
                    depth++;
                }
            } else {
                depth--;
                post[post_count++] = b;
            }
        }
        for (u32 i = 0; i < post_count; i++) {
            u32 b = post[post_count - 1 - i];
            out->order[i] = b;
            out->rpo[b] = i;
        }
        out->count = post_count;
        out->idom[0] = 0;
        bool changed = true;
        while (changed) {
            changed = false;
            for (u32 i = 1; i < out->count; i++) {
                u32 b = out->order[i];
                U32_Array *predecessors = &ir->block_predecessors[b];
                u32 idom = IR_NO_VALUE;
                for (u32 p = 0; p < predecessors->count; p++) {
                    u32 from = predecessors->items[p];
                    if (from >= blocks || out->idom[from] == IR_NO_VALUE) continue;
                    idom = idom == IR_NO_VALUE ? from : cfg_intersect(out, from, idom);
                }
                if (idom != out->idom[b]) {
                    out->idom[b] = idom;
                    changed = true;
                }
            }
        }
        // Discover natural loops (one entry per header in RPO order).
        u32 *headers = ARENA_PUSH_ARRAY(scratch.arena, u32, out->count + 1);
        u32 header_count = 0;
        for (u32 i = 0; i < out->count; i++) {
            u32 h = out->order[i];
            U32_Array *predecessors = &ir->block_predecessors[h];
            bool is_header = false;
            for (u32 p = 0; p < predecessors->count && !is_header; p++) {
                u32 from = predecessors->items[p];
                if (from < blocks && out->rpo[from] != IR_NO_VALUE && ir_cfg_dominates(out, h, from)) is_header = true;
            }
            if (is_header) headers[header_count++] = h;
        }
        out->loop_count = header_count;
        if (header_count > 0) {
            out->loop_headers = ARENA_PUSH_ARRAY(arena, u32, header_count);
            out->loop_outside = ARENA_PUSH_ARRAY(arena, u32, header_count);
            out->loop_outside_count = ARENA_PUSH_ARRAY(arena, u32, header_count);
            out->loop_members = ARENA_PUSH_ARRAY(arena, u64, (u64)header_count * block_words);
            u8 *in_loop = ARENA_PUSH_ARRAY(scratch.arena, u8, blocks + 1);
            for (u32 l = 0; l < header_count; l++) {
                u32 h = headers[l];
                out->loop_headers[l] = h;
                out->loop_outside[l] = IR_NO_VALUE;
                out->loop_outside_count[l] = 0;
                for (u32 b = 0; b < blocks; b++) in_loop[b] = 0;
                in_loop[h] = 1;
                u32 work = 0;
                U32_Array *predecessors = &ir->block_predecessors[h];
                for (u32 p = 0; p < predecessors->count; p++) {
                    u32 from = predecessors->items[p];
                    if (from >= blocks || out->rpo[from] == IR_NO_VALUE) continue;
                    if (ir_cfg_dominates(out, h, from)) {
                        if (!in_loop[from]) {
                            in_loop[from] = 1;
                            stack[work++] = from;
                        }
                    } else {
                        out->loop_outside[l] = from;
                        out->loop_outside_count[l]++;
                    }
                }
                while (work > 0) {
                    u32 b = stack[--work];
                    U32_Array *from_list = &ir->block_predecessors[b];
                    for (u32 p = 0; p < from_list->count; p++) {
                        u32 pred = from_list->items[p];
                        if (pred < blocks && out->rpo[pred] != IR_NO_VALUE && !in_loop[pred]) {
                            in_loop[pred] = 1;
                            stack[work++] = pred;
                        }
                    }
                }
                u64 *bits = out->loop_members + (u64)l * block_words;
                for (u32 b = 0; b < blocks; b++) {
                    if (in_loop[b]) {
                        bits[b >> 6] |= (u64)1 << (b & 63);
                        out->block_depths[b]++;
                        out->block_cyclic[b] = 1;
                    }
                }
            }
        }
        scratch_end(scratch);
    }
}
