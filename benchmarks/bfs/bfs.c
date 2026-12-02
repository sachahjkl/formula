// Breadth-first search on a SIDE x SIDE grid where 30% of the cells are walls,
// from each of the four corners: a queue of cell numbers and an array of
// distances. The result is the count of the cells reached and the sum of
// their distances, over the four searches.
#include <inttypes.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>

#define SIDE 2048
#define CELLS (SIDE * SIDE)

// A linear congruential generator of 64 bits (the constants of Knuth's MMIX),
// the same in the four languages.
static uint64_t random_state = 42;

static uint32_t random_next(void) {
    random_state = random_state * 6364136223846793005u + 1442695040888963407u;
    return (uint32_t)(random_state >> 32);
}

int main(void) {
    uint8_t *wall = malloc(CELLS);
    int32_t *distance = malloc(CELLS * sizeof(int32_t));
    uint32_t *queue = malloc(CELLS * sizeof(uint32_t));
    if (wall == NULL || distance == NULL || queue == NULL) return 1;
    for (int i = 0; i < CELLS; i++) wall[i] = random_next() % 100 < 30;
    const uint32_t corners[4] = {0, SIDE - 1, CELLS - SIDE, CELLS - 1};
    for (int c = 0; c < 4; c++) wall[corners[c]] = 0;

    uint64_t reached = 0;
    uint64_t distances = 0;
    for (int c = 0; c < 4; c++) {
        for (int i = 0; i < CELLS; i++) distance[i] = -1;
        size_t head = 0;
        size_t tail = 0;
        distance[corners[c]] = 0;
        queue[tail++] = corners[c];
        while (head < tail) {
            uint32_t cell = queue[head++];
            uint32_t x = cell % SIDE;
            uint32_t y = cell / SIDE;
            int32_t next = distance[cell] + 1;
            reached++;
            distances += (uint64_t)distance[cell];
            uint32_t neighbours[4];
            int count = 0;
            if (y > 0) neighbours[count++] = cell - SIDE;
            if (y < SIDE - 1) neighbours[count++] = cell + SIDE;
            if (x > 0) neighbours[count++] = cell - 1;
            if (x < SIDE - 1) neighbours[count++] = cell + 1;
            for (int n = 0; n < count; n++) {
                uint32_t other = neighbours[n];
                if (!wall[other] && distance[other] < 0) {
                    distance[other] = next;
                    queue[tail++] = other;
                }
            }
        }
    }
    printf("%" PRIu64 " %" PRIu64 "\n", reached, distances);
    free(wall);
    free(distance);
    free(queue);
    return 0;
}
