// Counts the ways to put N queens on an N x N board with no two on one row,
// column or diagonal: a depth-first search with one call for each row, and
// the taken columns and diagonals as bit masks.
#include <inttypes.h>
#include <stdint.h>
#include <stdio.h>

#define N 14

// columns, left and right hold the columns that a queen above takes, in this
// row, by its column and by its two diagonals.
static uint64_t solve(uint32_t columns, uint32_t left, uint32_t right, uint32_t all) {
    if (columns == all) return 1;
    uint64_t count = 0;
    uint32_t free = all & ~(columns | left | right);
    while (free != 0) {
        uint32_t bit = free & -free;
        free ^= bit;
        count += solve(columns | bit, (left | bit) << 1, (right | bit) >> 1, all);
    }
    return count;
}

int main(void) {
    printf("%" PRIu64 "\n", solve(0, 0, 0, (1u << N) - 1));
    return 0;
}
