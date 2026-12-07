// Compact 16-byte relative-pointer arena tree/DAG traversal:
// C reference matching Formula rel_tree_walk.fm.
#include <inttypes.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>

#define NODE_COUNT 262144
#define QUERY_COUNT 1500000

typedef struct Rel_Node Rel_Node;
struct Rel_Node {
    uint32_t key;
    int32_t weight;
    int32_t left_off;
    int32_t right_off;
};

static uint64_t random_state = 42;

static uint32_t random_next(void) {
    random_state = random_state * 6364136223846793005ULL + 1442695040888963407ULL;
    return (uint32_t)(random_state >> 32);
}

static inline Rel_Node *rel_load(const int32_t *field) {
    int32_t off = *field;
    if (off == 0) return NULL;
    return (Rel_Node *)((const uint8_t *)field + (intptr_t)off);
}

static inline void rel_store(int32_t *field, const Rel_Node *target) {
    if (target == NULL) {
        *field = 0;
    } else {
        *field = (int32_t)((const uint8_t *)target - (const uint8_t *)field);
    }
}

static uint64_t walk_query(const Rel_Node *root, uint32_t target) {
    const Rel_Node *cur = root;
    uint64_t acc = 0;
    uint32_t depth = 0;
    while (cur != NULL) {
        uint32_t k = cur->key;
        acc = (acc * 31ULL) + (uint64_t)(uint32_t)cur->weight + (uint64_t)(k ^ depth);
        if (target == k) break;
        if (target < k) {
            cur = rel_load(&cur->left_off);
        } else {
            cur = rel_load(&cur->right_off);
        }
        depth += 1;
    }
    return acc;
}

static uint64_t dfs_sum(const Rel_Node *root) {
    const Rel_Node *stack[64];
    int sp = 0;
    stack[sp++] = root;
    uint64_t total = 0;
    while (sp > 0) {
        const Rel_Node *n = stack[--sp];
        total = (total + (uint64_t)n->key) ^ ((uint64_t)(uint32_t)n->weight << 11);
        const Rel_Node *r = rel_load(&n->right_off);
        if (r != NULL) stack[sp++] = r;
        const Rel_Node *l = rel_load(&n->left_off);
        if (l != NULL) stack[sp++] = l;
    }
    return total;
}

int main(void) {
    Rel_Node *nodes = (Rel_Node *)calloc(NODE_COUNT, sizeof(Rel_Node));
    uint32_t *perm = (uint32_t *)malloc((size_t)NODE_COUNT * sizeof(uint32_t));
    if (!nodes || !perm) return 1;

    for (uint32_t i = 0; i < NODE_COUNT; i++) perm[i] = i;
    for (int i = NODE_COUNT - 1; i > 0; i--) {
        int j = (int)(random_next() % (uint32_t)(i + 1));
        uint32_t tmp = perm[i];
        perm[i] = perm[j];
        perm[j] = tmp;
    }

    for (int h = 0; h < NODE_COUNT; h++) {
        int slot = (int)perm[h];
        uint32_t idx1 = (uint32_t)(h + 1);
        uint32_t level = 0;
        uint32_t t = idx1;
        while (t > 1) {
            t >>= 1;
            level += 1;
        }
        uint32_t pos = idx1 - (1u << level);
        uint32_t step = (uint32_t)NODE_COUNT >> (level + 1);
        uint32_t key = (pos * 2u + 1u) * step;

        nodes[slot].key = key;
        nodes[slot].weight = (int32_t)((key * 2654435761u) >> 16) - 32768;
        int left_h = 2 * h + 1;
        int right_h = 2 * h + 2;
        rel_store(&nodes[slot].left_off, left_h < NODE_COUNT ? &nodes[perm[left_h]] : NULL);
        rel_store(&nodes[slot].right_off, right_h < NODE_COUNT ? &nodes[perm[right_h]] : NULL);
    }

    const Rel_Node *root = &nodes[perm[0]];
    uint64_t checksum = dfs_sum(root);

    for (int q = 0; q < QUERY_COUNT; q++) {
        uint32_t target = (random_next() & (NODE_COUNT - 1u)) + 1u;
        checksum = (checksum ^ walk_query(root, target)) * 1099511628211ULL;
    }

    printf("%" PRIu64 "\n", checksum);
    free(perm);
    free(nodes);
    return 0;
}
