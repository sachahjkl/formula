// Binary trees built and freed: a stretch tree of depth MAX_DEPTH + 1, a tree
// that lives to the end, then many trees of each depth from MIN_DEPTH to
// MAX_DEPTH by steps of 2, each built, walked and freed. The result is the sum
// of the node counts of all the walks. The nodes of a tree come from an arena,
// and a reset of the arena frees the tree, matching the Odin and formula versions.
#include <inttypes.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>

#define MIN_DEPTH 4
#define MAX_DEPTH 16

typedef struct Node {
    struct Node *left;
    struct Node *right;
} Node;

typedef struct Arena {
    Node *nodes;
    size_t used;
    size_t capacity;
} Arena;

static Arena arena_make(size_t capacity) {
    Arena a;
    a.nodes = malloc(capacity * sizeof(Node));
    if (a.nodes == NULL) exit(1);
    a.used = 0;
    a.capacity = capacity;
    return a;
}

static Node *tree_make(Arena *a, int depth) {
    if (a->used >= a->capacity) exit(1);
    Node *node = &a->nodes[a->used++];
    if (depth > 0) {
        node->left = tree_make(a, depth - 1);
        node->right = tree_make(a, depth - 1);
    } else {
        node->left = NULL;
        node->right = NULL;
    }
    return node;
}

static uint64_t tree_check(const Node *node) {
    uint64_t count = 1;
    if (node->left != NULL) count += tree_check(node->left) + tree_check(node->right);
    return count;
}

int main(void) {
    Arena work = arena_make((size_t)2 << (MAX_DEPTH + 1));
    Arena lasting = arena_make((size_t)2 << MAX_DEPTH);
    uint64_t total = 0;
    Node *stretch = tree_make(&work, MAX_DEPTH + 1);
    total += tree_check(stretch);
    work.used = 0;
    Node *long_lived = tree_make(&lasting, MAX_DEPTH);
    for (int depth = MIN_DEPTH; depth <= MAX_DEPTH; depth += 2) {
        int iterations = 1 << (MAX_DEPTH - depth + MIN_DEPTH);
        for (int i = 0; i < iterations; i++) {
            Node *tree = tree_make(&work, depth);
            total += tree_check(tree);
            work.used = 0;
        }
    }
    total += tree_check(long_lived);
    free(work.nodes);
    free(lasting.nodes);
    printf("%" PRIu64 "\n", total);
    return 0;
}
