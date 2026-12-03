// 3D ray-AABB slab intersection and balanced BVH traversal in f64:
// stresses branchless FP min/max, if-conversion/cmov, and FP register pressure.
#include <inttypes.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>

#define LEAF_COUNT 8192
#define NODE_COUNT (LEAF_COUNT * 2 - 1)
#define RAY_COUNT 350000

static uint64_t random_state = 42;

static uint32_t random_next(void) {
    random_state = random_state * 6364136223846793005ULL + 1442695040888963407ULL;
    return (uint32_t)(random_state >> 32);
}

typedef struct {
    double min_x, min_y, min_z;
    double max_x, max_y, max_z;
    int32_t left;
    int32_t right;
} Node;

typedef struct {
    double origin_x, origin_y, origin_z;
    double inv_x, inv_y, inv_z;
} Ray;

static inline double min_f64(double a, double b) { return a < b ? a : b; }
static inline double max_f64(double a, double b) { return a > b ? a : b; }

static inline bool intersect_aabb(const Node *node, const Ray *ray, double max_distance, double *out_t) {
    double tx1 = (node->min_x - ray->origin_x) * ray->inv_x;
    double tx2 = (node->max_x - ray->origin_x) * ray->inv_x;
    double t_near = min_f64(tx1, tx2);
    double t_far = max_f64(tx1, tx2);

    double ty1 = (node->min_y - ray->origin_y) * ray->inv_y;
    double ty2 = (node->max_y - ray->origin_y) * ray->inv_y;
    t_near = max_f64(t_near, min_f64(ty1, ty2));
    t_far = min_f64(t_far, max_f64(ty1, ty2));

    double tz1 = (node->min_z - ray->origin_z) * ray->inv_z;
    double tz2 = (node->max_z - ray->origin_z) * ray->inv_z;
    t_near = max_f64(t_near, min_f64(tz1, tz2));
    t_far = min_f64(t_far, max_f64(tz1, tz2));

    if (t_far >= max_f64(t_near, 0.0) && t_near < max_distance) {
        *out_t = t_near > 0.0 ? t_near : 0.0;
        return true;
    }
    *out_t = max_distance;
    return false;
}

static int32_t trace_ray(const Node *nodes, const Ray *ray, double *out_t) {
    int32_t stack[64];
    int sp = 0;
    stack[sp++] = 0;
    double best_t = 1e9;
    int32_t best_leaf = -1;

    while (sp > 0) {
        int32_t node_index = stack[--sp];
        const Node *node = &nodes[node_index];
        double hit_t = best_t;
        if (!intersect_aabb(node, ray, best_t, &hit_t)) continue;
        if (node->left < 0) {
            if (hit_t < best_t) {
                best_t = hit_t;
                best_leaf = node_index;
            }
        } else {
            stack[sp] = node->right;
            stack[sp + 1] = node->left;
            sp += 2;
        }
    }
    *out_t = best_t;
    return best_leaf;
}

static void build_bvh(Node *nodes) {
    int first_leaf = LEAF_COUNT - 1;
    for (int leaf = 0; leaf < LEAF_COUNT; leaf++) {
        int gx = leaf & 31;
        int gy = (leaf >> 5) & 15;
        int gz = (leaf >> 9) & 15;
        double jx = (double)(random_next() & 63u) * 0.015625;
        double jy = (double)(random_next() & 63u) * 0.015625;
        double jz = (double)(random_next() & 63u) * 0.015625;
        double cx = (double)gx * 2.0 + jx;
        double cy = (double)gy * 2.0 + jy;
        double cz = (double)gz * 2.0 + jz;
        Node *n = &nodes[first_leaf + leaf];
        n->min_x = cx; n->min_y = cy; n->min_z = cz;
        n->max_x = cx + 0.85; n->max_y = cy + 0.85; n->max_z = cz + 0.85;
        n->left = -1; n->right = -1;
    }
    for (int index = first_leaf - 1; index >= 0; index--) {
        int left_child = index * 2 + 1;
        int right_child = index * 2 + 2;
        const Node *a = &nodes[left_child];
        const Node *b = &nodes[right_child];
        Node *n = &nodes[index];
        n->min_x = min_f64(a->min_x, b->min_x);
        n->min_y = min_f64(a->min_y, b->min_y);
        n->min_z = min_f64(a->min_z, b->min_z);
        n->max_x = max_f64(a->max_x, b->max_x);
        n->max_y = max_f64(a->max_y, b->max_y);
        n->max_z = max_f64(a->max_z, b->max_z);
        n->left = (int32_t)left_child;
        n->right = (int32_t)right_child;
    }
}

int main(void) {
    Node *nodes = (Node *)malloc((size_t)NODE_COUNT * sizeof(Node));
    if (nodes == NULL) return 1;
    build_bvh(nodes);

    random_state = 142;
    uint64_t hit_count = 0;
    uint64_t checksum = 0x9E3779B97F4A7C15ULL;
    for (int i = 0; i < RAY_COUNT; i++) {
        double ox = (double)(random_next() & 4095u) * 0.015625 - 4.0;
        double oy = (double)(random_next() & 2047u) * 0.015625 - 2.0;
        double oz = -5.0;
        double dx = (double)((int32_t)(random_next() & 255u) - 128) * 0.0078125 + 0.01;
        double dy = (double)((int32_t)(random_next() & 255u) - 128) * 0.0078125 + 0.01;
        double dz = 1.0 + (double)(random_next() & 127u) * 0.0078125;
        if (dx == 0.0) dx = 0.001;
        if (dy == 0.0) dy = 0.001;
        Ray ray = {ox, oy, oz, 1.0 / dx, 1.0 / dy, 1.0 / dz};
        double hit_t = 0.0;
        int32_t hit_leaf = trace_ray(nodes, &ray, &hit_t);
        if (hit_leaf >= 0) {
            hit_count++;
            uint64_t quantized = (uint64_t)(int64_t)(hit_t * 1000.0);
            checksum = (checksum * 1099511628211ULL) ^ (uint64_t)hit_leaf ^ (quantized << 16);
        }
    }
    printf("%" PRIu64 "\n", checksum ^ hit_count);
    free(nodes);
    return 0;
}
