// Binary trees built and freed: a stretch tree of depth MAX_DEPTH + 1, a tree
// that lives to the end, then many trees of each depth from MIN_DEPTH to
// MAX_DEPTH by steps of 2, each built, walked and freed. The result is the sum
// of the node counts of all the walks. Each node is one malloc and one free.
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

static Node *tree_make(int depth) {
    Node *node = malloc(sizeof(Node));
    if (node == NULL) exit(1);
    if (depth > 0) {
        node->left = tree_make(depth - 1);
        node->right = tree_make(depth - 1);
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

static void tree_free(Node *node) {
    if (node->left != NULL) {
        tree_free(node->left);
        tree_free(node->right);
    }
    free(node);
}

int main(void) {
    uint64_t total = 0;
    Node *stretch = tree_make(MAX_DEPTH + 1);
    total += tree_check(stretch);
    tree_free(stretch);
    Node *long_lived = tree_make(MAX_DEPTH);
    for (int depth = MIN_DEPTH; depth <= MAX_DEPTH; depth += 2) {
        int iterations = 1 << (MAX_DEPTH - depth + MIN_DEPTH);
        for (int i = 0; i < iterations; i++) {
            Node *tree = tree_make(depth);
            total += tree_check(tree);
            tree_free(tree);
        }
    }
    total += tree_check(long_lived);
    tree_free(long_lived);
    printf("%" PRIu64 "\n", total);
    return 0;
}
