// The pairing of two f64 chains of one block into SSE2 vectors (superword
// level parallelism) in the release mode (src/md/infrastructure/
// compiler_architecture.md, "Pairs of f64 lanes"): two stores of f64 8 bytes
// apart, or the sum of two like operations, seed a tree of pairs of like
// operations; adjacent loads become one load of 16 bytes, one value used in
// both lanes a broadcast, any other pair a gather of two scalars. Each lane
// runs the scalar operation of its element, so the bits do not change.
#include "ir.h"

#define PAIR_NODES_MOST 64
#define PAIR_ROOTS_MOST 32
#define PAIR_DEPTH_MOST 8
#define PAIR_BLOCK_MOST 4096
#define PAIR_STORES_MOST 256

enum { PAIR_OP, PAIR_LOAD, PAIR_BROADCAST, PAIR_GATHER };
enum { PAIR_ROOT_STORE, PAIR_ROOT_SUM };

typedef struct Pair_Node {
    u32 lanes[2];
    u8 kind;
    bool demoted;     // an operation that other code reads: a gather of its lanes
    bool reached;
    u32 children[2];  // of an operation: the nodes of its operands a and b
    u32 vector;       // the emitted vector, or IR_NO_VALUE
    u8 operation;     // of an operation: its Vector_Op, kept before its lanes go
} Pair_Node;

typedef struct Pair_Root {
    u8 kind;
    bool dropped;
    u32 first;        // a store: the earlier one; a sum: the addition
    u32 second;       // a store: the later one
    u32 lane_first;   // a store: the lane of the earlier store
    u32 child;
} Pair_Root;

typedef struct Pairing {
    Ir *ir;
    u32 block;
    u32 count;        // the values when the pass started: the bound of the arrays by value
    u32 *position;    // by value: its index in the block + 1, or 0
    u32 *uses;        // by value: its uses in the procedure
    u32 *covered;     // by value: the uses that vector code takes
    Pair_Node nodes[PAIR_NODES_MOST];
    u32 node_count;
    Pair_Root roots[PAIR_ROOTS_MOST];
    u32 root_count;
} Pairing;

// The address of a load or a store: base, index, scale, displacement, width.
typedef struct Pair_Address {
    u32 base;
    u32 index;
    u32 scale;
    i64 displacement;
    u64 width;
} Pair_Address;

// By a pointer: a struct of more than 16 bytes is no return value
// (bootstrap.md, "The C of the compiler").
static void pair_address(Ir *ir, u32 v, Pair_Address *out) {
    Pair_Address result;
    result.base = operand(ir, ir->a[v]);
    result.index = ir->c[v] == IR_NO_VALUE ? IR_NO_VALUE : operand(ir, ir->c[v]);
    result.scale = ir->b2[v] >> ADDRESS_SCALE_SHIFT;
    result.displacement = ir->constants[v];
    Ir_Type type = ir->ops[v] == IR_LOAD ? (Ir_Type)ir->types[v] : (Ir_Type)ir->types[operand(ir, ir->b[v])];
    result.width = ir_size(type);
    *out = result;
}

// Two accesses that never meet: the same base and index, apart; or two slots.
static bool pair_disjoint(Ir *ir, u32 x, u32 y) {
    Pair_Address p;
    Pair_Address q;
    pair_address(ir, x, &p);
    pair_address(ir, y, &q);
    bool result = false;
    if (p.base == q.base && p.index == q.index && p.scale == q.scale) {
        result = p.displacement + (i64)p.width <= q.displacement || q.displacement + (i64)q.width <= p.displacement;
    } else if (p.base != q.base && ir->ops[p.base] == IR_SLOT && ir->ops[q.base] == IR_SLOT) {
        result = true;
    }
    return result;
}

// Whether the access at one end of a range of the block can move to its
// other end: no effect between but loads (and stores, when the access is a
// load) that it never meets.
static bool pair_movable(Pairing *p, u32 access, u32 from, u32 to) {
    Ir *ir = p->ir;
    U32_Array *list = &ir->block_instructions[p->block];
    u32 low = from < to ? from : to;
    u32 high = from < to ? to : from;
    bool result = true;
    for (u32 k = low + 1; k < high && result; k++) {
        u32 w = list->items[k];
        Ir_Op op = (Ir_Op)ir->ops[w];
        if (op == IR_LOAD && !(ir->b2[w] & LOAD_VOLATILE)) {
            if (ir->ops[access] == IR_STORE && !pair_disjoint(ir, access, w)) result = false;
        } else if (op == IR_STORE) {
            if (!pair_disjoint(ir, access, w)) result = false;
        } else if (has_effect(op) || op == IR_LOAD) {
            result = false;
        }
    }
    return result;
}

static bool pair_like_op(Ir_Op op) {
    return op == IR_ADD || op == IR_SUBTRACT || op == IR_MULTIPLY || op == IR_DIVIDE;
}

static u32 pair_node(Pairing *p, u32 v0, u32 v1, u32 depth) {
    Ir *ir = p->ir;
    u32 result = IR_NO_VALUE;
    for (u32 i = 0; i < p->node_count && result == IR_NO_VALUE; i++) {
        if (p->nodes[i].lanes[0] == v0 && p->nodes[i].lanes[1] == v1) result = i;
    }
    bool floats = v0 < p->count && v1 < p->count && ir->types[v0] == IR_F64 && ir->types[v1] == IR_F64;
    if (result == IR_NO_VALUE && floats && p->node_count < PAIR_NODES_MOST) {
        result = p->node_count++;
        Pair_Node *n = &p->nodes[result];
        n->lanes[0] = v0;
        n->lanes[1] = v1;
        n->demoted = false;
        n->reached = false;
        n->children[0] = IR_NO_VALUE;
        n->children[1] = IR_NO_VALUE;
        n->vector = IR_NO_VALUE;
        n->operation = 0;
        n->kind = PAIR_GATHER;
        bool inside = p->position[v0] != 0 && p->position[v1] != 0;
        Ir_Op op = (Ir_Op)ir->ops[v0];
        if (v0 == v1) {
            n->kind = PAIR_BROADCAST;
        } else if (inside && op == IR_LOAD && ir->ops[v1] == IR_LOAD && !(ir->b2[v0] & LOAD_VOLATILE) && !(ir->b2[v1] & LOAD_VOLATILE)) {
            Pair_Address a0;
            Pair_Address a1;
            pair_address(ir, v0, &a0);
            pair_address(ir, v1, &a1);
            bool adjacent = a0.base == a1.base && a0.index == a1.index && a0.scale == a1.scale && a1.displacement == a0.displacement + 8;
            // The vector load sits at the earlier of the two: the later one moves up to it.
            u32 early = p->position[v0] < p->position[v1] ? v0 : v1;
            u32 late = early == v0 ? v1 : v0;
            if (adjacent && pair_movable(p, late, p->position[late] - 1, p->position[early] - 1)) n->kind = PAIR_LOAD;
        } else if (inside && pair_like_op(op) && ir->ops[v1] == op && depth < PAIR_DEPTH_MOST) {
            u32 a = pair_node(p, operand(ir, ir->a[v0]), operand(ir, ir->a[v1]), depth + 1);
            u32 b = a == IR_NO_VALUE ? IR_NO_VALUE : pair_node(p, operand(ir, ir->b[v0]), operand(ir, ir->b[v1]), depth + 1);
            n = &p->nodes[result];
            if (a != IR_NO_VALUE && b != IR_NO_VALUE) {
                n->kind = PAIR_OP;
                n->operation = (u8)(op == IR_ADD ? VECTOR_ADD : op == IR_SUBTRACT ? VECTOR_SUBTRACT : op == IR_MULTIPLY ? VECTOR_MULTIPLY : VECTOR_DIVIDE);
                n->children[0] = a;
                n->children[1] = b;
            }
        }
    }
    return result;
}

static bool pair_vector_node(Pairing *p, u32 node) {
    Pair_Node *n = &p->nodes[node];
    return n->kind == PAIR_LOAD || (n->kind == PAIR_OP && !n->demoted);
}

static void pair_reach(Pairing *p, u32 node) {
    Pair_Node *n = &p->nodes[node];
    if (!n->reached) {
        n->reached = true;
        if (n->kind == PAIR_OP && !n->demoted) {
            pair_reach(p, n->children[0]);
            pair_reach(p, n->children[1]);
        }
    }
}

static void pair_cover(Pairing *p, u32 node) {
    if (pair_vector_node(p, node)) {
        p->covered[p->nodes[node].lanes[0]]++;
        p->covered[p->nodes[node].lanes[1]]++;
    }
}

// The nodes that the roots reach, and the uses that vector code takes. An
// operation whose lanes other code reads becomes a gather; a root whose
// child is no vector goes. Until nothing changes.
static void pair_settle(Pairing *p) {
    bool changed = true;
    while (changed) {
        changed = false;
        for (u32 i = 0; i < p->node_count; i++) {
            p->nodes[i].reached = false;
            p->covered[p->nodes[i].lanes[0]] = 0;
            p->covered[p->nodes[i].lanes[1]] = 0;
        }
        for (u32 r = 0; r < p->root_count; r++) {
            Pair_Root *root = &p->roots[r];
            bool vector_child = root->kind == PAIR_ROOT_STORE ? pair_vector_node(p, root->child) :
                                (p->nodes[root->child].kind == PAIR_OP && !p->nodes[root->child].demoted);
            if (!root->dropped && !vector_child) {
                root->dropped = true;
                changed = true;
            }
            if (!root->dropped) {
                pair_reach(p, root->child);
                pair_cover(p, root->child);
            }
        }
        for (u32 i = 0; i < p->node_count; i++) {
            Pair_Node *n = &p->nodes[i];
            if (n->reached && n->kind == PAIR_OP && !n->demoted) {
                pair_cover(p, n->children[0]);
                pair_cover(p, n->children[1]);
            }
        }
        for (u32 i = 0; i < p->node_count; i++) {
            Pair_Node *n = &p->nodes[i];
            bool whole = p->covered[n->lanes[0]] == p->uses[n->lanes[0]] && p->covered[n->lanes[1]] == p->uses[n->lanes[1]];
            if (n->reached && n->kind == PAIR_OP && !n->demoted && !whole) {
                n->demoted = true;
                changed = true;
            }
        }
    }
}

// The instructions that the pairing saves: each vector operation, load and
// store takes the place of two; a broadcast, a gather and the two lanes of a
// sum cost two.
static i32 pair_profit(Pairing *p) {
    i32 result = 0;
    for (u32 i = 0; i < p->node_count; i++) {
        Pair_Node *n = &p->nodes[i];
        if (!n->reached) continue;
        bool whole = p->covered[n->lanes[0]] == p->uses[n->lanes[0]] && p->covered[n->lanes[1]] == p->uses[n->lanes[1]];
        if (n->kind == PAIR_OP && !n->demoted) result += 1;
        else if (n->kind == PAIR_LOAD) result += whole ? 1 : -1;
        else result -= 2;
    }
    for (u32 r = 0; r < p->root_count; r++) {
        if (p->roots[r].dropped) continue;
        result += p->roots[r].kind == PAIR_ROOT_STORE ? 1 : -2;
    }
    return result;
}

static u32 pair_emit_value(Ir *ir, U32_Array *out, u32 block, Ir_Op op, Ir_Type type, u32 a, u32 b, u32 c, u8 b2) {
    u32 result = value_append(ir, op, type, block);
    ir->a[result] = a;
    ir->b[result] = b;
    ir->c[result] = c;
    ir->b2[result] = b2;
    u32_array_push(ir->arena, out, result);
    return result;
}

static u32 pair_emit(Pairing *p, U32_Array *out, u32 node) {
    Ir *ir = p->ir;
    Pair_Node *n = &p->nodes[node];
    if (n->vector == IR_NO_VALUE) {
        if (n->kind == PAIR_OP && !n->demoted) {
            u32 a = pair_emit(p, out, n->children[0]);
            u32 b = pair_emit(p, out, n->children[1]);
            u32 value = pair_emit_value(ir, out, p->block, IR_VECTOR_VALUE, IR_V128, a, b, IR_F64, n->operation);
            p->nodes[node].vector = value;
        } else if (n->kind == PAIR_BROADCAST) {
            u32 value = pair_emit_value(ir, out, p->block, IR_VECTOR_BROADCAST, IR_V128, n->lanes[0], IR_NO_VALUE, IR_F64, 0);
            p->nodes[node].vector = value;
        } else if (n->kind == PAIR_LOAD) {
            fault_stop(__FILE__, __LINE__, "a pair of loads after its first use");
        } else {
            u32 value = pair_emit_value(ir, out, p->block, IR_VECTOR_PAIR, IR_V128, n->lanes[0], n->lanes[1], IR_NO_VALUE, 0);
            p->nodes[node].vector = value;
        }
    }
    return p->nodes[node].vector;
}

// The seeds of a block: two stores of f64 8 bytes apart, and sums of two
// like operations.
static void pair_roots_find(Pairing *p) {
    Ir *ir = p->ir;
    U32_Array *list = &ir->block_instructions[p->block];
    u32 stores = 0;
    for (u32 k = 0; k < list->count; k++) stores += ir->ops[list->items[k]] == IR_STORE;
    for (u32 k = 0; k < list->count && p->root_count < PAIR_ROOTS_MOST; k++) {
        u32 v = list->items[k];
        if (ir->ops[v] == IR_STORE && stores <= PAIR_STORES_MOST && ir->types[operand(ir, ir->b[v])] == IR_F64) {
            Pair_Address a0;
            pair_address(ir, v, &a0);
            bool rooted = false;
            for (u32 r = 0; r < p->root_count; r++) rooted = rooted || p->roots[r].first == v || p->roots[r].second == v;
            for (u32 j = 0; j < list->count && !rooted; j++) {
                u32 w = list->items[j];
                if (w == v || ir->ops[w] != IR_STORE || ir->types[operand(ir, ir->b[w])] != IR_F64) continue;
                bool taken = false;
                for (u32 r = 0; r < p->root_count; r++) taken = taken || p->roots[r].first == w || p->roots[r].second == w;
                if (taken) continue;
                Pair_Address a1;
                pair_address(ir, w, &a1);
                bool adjacent = a0.base == a1.base && a0.index == a1.index && a0.scale == a1.scale && a1.displacement == a0.displacement + 8;
                u32 early = k < j ? v : w;
                u32 late = k < j ? w : v;
                if (!adjacent || !pair_movable(p, early, p->position[early] - 1, p->position[late] - 1)) continue;
                u32 child = pair_node(p, operand(ir, ir->b[v]), operand(ir, ir->b[w]), 0);
                if (child == IR_NO_VALUE || p->root_count == PAIR_ROOTS_MOST) continue;
                Pair_Root *root = &p->roots[p->root_count++];
                root->kind = PAIR_ROOT_STORE;
                root->dropped = false;
                root->first = early;
                root->second = late;
                root->lane_first = early == v ? 0 : 1;
                root->child = child;
                rooted = true;
            }
        } else if (ir->ops[v] == IR_ADD && ir->types[v] == IR_F64) {
            u32 x0 = operand(ir, ir->a[v]);
            u32 x1 = operand(ir, ir->b[v]);
            bool like = x0 != x1 && x0 < p->count && x1 < p->count && p->position[x0] != 0 && p->position[x1] != 0 && pair_like_op((Ir_Op)ir->ops[x0]) && ir->ops[x1] == ir->ops[x0];
            u32 child = like ? pair_node(p, x0, x1, 0) : IR_NO_VALUE;
            if (child != IR_NO_VALUE) {
                Pair_Root *root = &p->roots[p->root_count++];
                root->kind = PAIR_ROOT_SUM;
                root->dropped = false;
                root->first = v;
                root->second = IR_NO_VALUE;
                root->lane_first = 0;
                root->child = child;
            }
        }
    }
}

static void pair_block(Pairing *p, Arena *scratch) {
    Ir *ir = p->ir;
    U32_Array *list = &ir->block_instructions[p->block];
    for (u32 k = 0; k < list->count; k++) {
        if (list->items[k] < p->count) p->position[list->items[k]] = k + 1;
    }
    p->node_count = 0;
    p->root_count = 0;
    pair_roots_find(p);
    if (p->root_count > 0) {
        pair_settle(p);
        if (pair_profit(p) > 0) {
            // The lanes that the vectors replace, and the loads by their earlier lane.
            u8 *role = ARENA_PUSH_ARRAY(scratch, u8, ir->count + 1); // 1 removed, 2 the earlier load of a pair
            u32 *load_node = ARENA_PUSH_ARRAY(scratch, u32, ir->count + 1);
            for (u32 i = 0; i < p->node_count; i++) {
                Pair_Node *n = &p->nodes[i];
                if (!n->reached) continue;
                bool whole = p->covered[n->lanes[0]] == p->uses[n->lanes[0]] && p->covered[n->lanes[1]] == p->uses[n->lanes[1]];
                if (n->kind == PAIR_OP && !n->demoted) {
                    role[n->lanes[0]] = 1;
                    role[n->lanes[1]] = 1;
                } else if (n->kind == PAIR_LOAD) {
                    u32 early = p->position[n->lanes[0]] < p->position[n->lanes[1]] ? n->lanes[0] : n->lanes[1];
                    if (whole) {
                        role[n->lanes[0]] = 1;
                        role[n->lanes[1]] = 1;
                    }
                    load_node[early] = i + 1;
                }
            }
            u8 *root_of = ARENA_PUSH_ARRAY(scratch, u8, ir->count + 1);
            u32 *root_index = ARENA_PUSH_ARRAY(scratch, u32, ir->count + 1);
            for (u32 r = 0; r < p->root_count; r++) {
                Pair_Root *root = &p->roots[r];
                if (root->dropped) continue;
                if (root->kind == PAIR_ROOT_STORE) {
                    root_of[root->first] = 1;
                    root_of[root->second] = 2;
                    root_index[root->second] = r;
                } else {
                    root_of[root->first] = 3;
                    root_index[root->first] = r;
                }
            }
            U32_Array out = {0};
            for (u32 k = 0; k < list->count; k++) {
                u32 v = list->items[k];
                if (load_node[v] != 0) {
                    Pair_Node *n = &p->nodes[load_node[v] - 1];
                    u32 lane0 = n->lanes[0];
                    u32 load = pair_emit_value(ir, &out, p->block, IR_VECTOR_LOAD, IR_V128, operand(ir, ir->a[lane0]), IR_NO_VALUE, ir->c[lane0], (u8)(ir->b2[lane0] & ~LOAD_VOLATILE));
                    ir->constants[load] = ir->constants[lane0];
                    p->nodes[load_node[v] - 1].vector = load;
                }
                if (role[v] == 1 || root_of[v] == 1) {
                    ir->ops[v] = IR_NOP;
                    ir->replacements[v] = IR_NO_VALUE;
                    continue;
                }
                if (root_of[v] == 2) {
                    Pair_Root *root = &p->roots[root_index[v]];
                    u32 vector = pair_emit(p, &out, root->child);
                    u32 lane0 = root->lane_first == 0 ? root->first : root->second;
                    u32 store = pair_emit_value(ir, &out, p->block, IR_VECTOR_STORE, IR_VOID, operand(ir, ir->a[lane0]), vector, ir->c[lane0], ir->b2[lane0]);
                    ir->constants[store] = ir->constants[lane0];
                    ir->ops[v] = IR_NOP;
                    ir->replacements[v] = IR_NO_VALUE;
                    continue;
                }
                if (root_of[v] == 3) {
                    Pair_Root *root = &p->roots[root_index[v]];
                    u32 vector = pair_emit(p, &out, root->child);
                    u32 low = pair_emit_value(ir, &out, p->block, IR_VECTOR_EXTRACT, IR_F64, vector, IR_NO_VALUE, 0, 0);
                    u32 high = pair_emit_value(ir, &out, p->block, IR_VECTOR_EXTRACT, IR_F64, vector, IR_NO_VALUE, 1, 0);
                    ir->a[v] = low;
                    ir->b[v] = high;
                }
                u32_array_push(scratch, &out, v);
            }
            list = &ir->block_instructions[p->block];
            list->count = 0;
            for (u32 k = 0; k < out.count; k++) u32_array_push(ir->arena, list, out.items[k]);
        }
    }
    list = &ir->block_instructions[p->block];
    for (u32 k = 0; k < list->count; k++) {
        if (list->items[k] < p->count) p->position[list->items[k]] = 0;
    }
}

void values_pair(Ir *ir) {
    Temp scratch = scratch_begin(&ir->arena, 1);
    Pairing p;
    p.ir = ir;
    u32 count = ir->count;
    p.count = count;
    p.position = ARENA_PUSH_ARRAY(scratch.arena, u32, count + 1);
    p.uses = ARENA_PUSH_ARRAY(scratch.arena, u32, count + 1);
    p.covered = ARENA_PUSH_ARRAY(scratch.arena, u32, count + 1);
    u32 operands[512];
    bool any_f64 = false;
    for (u32 block = 0; block < ir->block_count; block++) {
        U32_Array *list = &ir->block_instructions[block];
        for (u32 k = 0; k < list->count; k++) {
            u32 v = list->items[k];
            if (ir->types[v] == IR_F64) any_f64 = true;
            u32 n = operands_of(ir, v, operands, 512);
            for (u32 i = 0; i < n; i++) {
                if (operands[i] < count) p.uses[operands[i]]++;
            }
        }
    }
    u32 blocks = ir->block_count;
    for (u32 block = 0; block < blocks && any_f64; block++) {
        if (ir->block_instructions[block].count > PAIR_BLOCK_MOST) continue;
        p.block = block;
        Temp temp = temp_begin(scratch.arena);
        pair_block(&p, scratch.arena);
        temp_end(temp);
    }
    scratch_end(scratch);
}
