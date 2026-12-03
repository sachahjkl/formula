// Binary-heap priority queue and CSR adjacency graph shortest path:
// stresses nested indexing and heap sift-down branches.
#include <inttypes.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>

#define VERTEX_COUNT 65536
#define DEGREE 8
#define EDGE_COUNT (VERTEX_COUNT * DEGREE)
#define SOURCE_COUNT 8
#define INFINITY_DIST 0x3FFFFFFFFFFFFFFFULL

static uint64_t random_state = 42;

static uint32_t random_next(void) {
    random_state = random_state * 6364136223846793005ULL + 1442695040888963407ULL;
    return (uint32_t)(random_state >> 32);
}

typedef struct {
    uint64_t distance;
    uint32_t vertex;
} Heap_Item;

static inline void heap_push(Heap_Item *heap, int *size, uint64_t distance, uint32_t vertex) {
    int pos = (*size)++;
    while (pos > 0) {
        int parent = (pos - 1) >> 1;
        if (heap[parent].distance <= distance) break;
        heap[pos] = heap[parent];
        pos = parent;
    }
    heap[pos].distance = distance;
    heap[pos].vertex = vertex;
}

static inline Heap_Item heap_pop(Heap_Item *heap, int *size) {
    Heap_Item top = heap[0];
    int new_size = --(*size);
    if (new_size > 0) {
        Heap_Item last = heap[new_size];
        int pos = 0;
        for (;;) {
            int left = pos * 2 + 1;
            if (left >= new_size) break;
            int right = left + 1;
            int smallest = left;
            if (right < new_size && heap[right].distance < heap[left].distance) {
                smallest = right;
            }
            if (last.distance <= heap[smallest].distance) break;
            heap[pos] = heap[smallest];
            pos = smallest;
        }
        heap[pos] = last;
    }
    return top;
}

static uint64_t dijkstra(const uint32_t *row_offsets, const uint32_t *edge_targets,
                         const uint32_t *edge_weights, uint64_t *distances,
                         Heap_Item *heap, uint32_t source) {
    for (int index = 0; index < VERTEX_COUNT; index++) {
        distances[index] = INFINITY_DIST;
    }
    distances[source] = 0;
    int heap_size = 0;
    heap_push(heap, &heap_size, 0, source);

    while (heap_size > 0) {
        Heap_Item item = heap_pop(heap, &heap_size);
        if (item.distance > distances[item.vertex]) continue;
        int start = (int)row_offsets[item.vertex];
        int end = (int)row_offsets[item.vertex + 1];
        for (int edge = start; edge < end; edge++) {
            uint32_t target = edge_targets[edge];
            uint64_t candidate = item.distance + (uint64_t)edge_weights[edge];
            if (candidate < distances[target]) {
                distances[target] = candidate;
                heap_push(heap, &heap_size, candidate, target);
            }
        }
    }

    uint64_t reached = 0;
    uint64_t sum = 0;
    for (int index = 0; index < VERTEX_COUNT; index++) {
        uint64_t d = distances[index];
        if (d < INFINITY_DIST) {
            reached++;
            sum += d;
        }
    }
    return sum ^ (reached << 32);
}

int main(void) {
    uint32_t *row_offsets = (uint32_t *)malloc((size_t)(VERTEX_COUNT + 1) * sizeof(uint32_t));
    uint32_t *edge_targets = (uint32_t *)malloc((size_t)EDGE_COUNT * sizeof(uint32_t));
    uint32_t *edge_weights = (uint32_t *)malloc((size_t)EDGE_COUNT * sizeof(uint32_t));
    uint64_t *distances = (uint64_t *)malloc((size_t)VERTEX_COUNT * sizeof(uint64_t));
    Heap_Item *heap = (Heap_Item *)malloc((size_t)(EDGE_COUNT + VERTEX_COUNT) * sizeof(Heap_Item));
    if (!row_offsets || !edge_targets || !edge_weights || !distances || !heap) return 1;

    for (int vertex = 0; vertex < VERTEX_COUNT; vertex++) {
        row_offsets[vertex] = (uint32_t)(vertex * DEGREE);
        int base = vertex * DEGREE;
        edge_targets[base + 0] = (uint32_t)((vertex + 1) & (VERTEX_COUNT - 1));
        edge_weights[base + 0] = (random_next() & 1023u) + 1u;
        edge_targets[base + 1] = (uint32_t)((vertex + 17) & (VERTEX_COUNT - 1));
        edge_weights[base + 1] = (random_next() & 1023u) + 1u;
        for (int slot = 2; slot < DEGREE; slot++) {
            edge_targets[base + slot] = random_next() & (VERTEX_COUNT - 1u);
            edge_weights[base + slot] = (random_next() & 1023u) + 1u;
        }
    }
    row_offsets[VERTEX_COUNT] = EDGE_COUNT;

    uint64_t checksum = 0x9E3779B97F4A7C15ULL;
    for (int run_index = 0; run_index < SOURCE_COUNT; run_index++) {
        uint32_t source = (uint32_t)(run_index * 7919) & (VERTEX_COUNT - 1u);
        uint64_t result = dijkstra(row_offsets, edge_targets, edge_weights, distances, heap, source);
        checksum = (checksum * 1099511628211ULL) ^ result;
    }
    printf("%" PRIu64 "\n", checksum);
    free(heap);
    free(distances);
    free(edge_weights);
    free(edge_targets);
    free(row_offsets);
    return 0;
}
