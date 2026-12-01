// The product of two random 512x512 matrices of f64 in the order i-k-j. The
// elements are integers from 0 to 15, so the checksum is exact.
#include <inttypes.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>

#define SIZE 512

// A linear congruential generator of 64 bits (the constants of Knuth's MMIX),
// the same in the four languages.
static uint64_t random_state = 42;

static uint32_t random_next(void) {
    random_state = random_state * 6364136223846793005u + 1442695040888963407u;
    return (uint32_t)(random_state >> 32);
}

static void multiply(const double *restrict a, const double *restrict b, double *restrict c) {
    for (int i = 0; i < SIZE; i++) {
        double *row_c = c + i * SIZE;
        for (int k = 0; k < SIZE; k++) {
            double a_ik = a[i * SIZE + k];
            const double *row_b = b + k * SIZE;
            for (int j = 0; j < SIZE; j++) row_c[j] += a_ik * row_b[j];
        }
    }
}

int main(void) {
    double *a = malloc(SIZE * SIZE * sizeof *a);
    double *b = malloc(SIZE * SIZE * sizeof *b);
    double *c = calloc(SIZE * SIZE, sizeof *c);
    if (a == NULL || b == NULL || c == NULL) return 1;
    for (int i = 0; i < SIZE * SIZE; i++) a[i] = (double)(random_next() >> 28);
    for (int i = 0; i < SIZE * SIZE; i++) b[i] = (double)(random_next() >> 28);
    multiply(a, b, c);
    double sum = 0.0;
    for (int i = 0; i < SIZE * SIZE; i++) sum += c[i];
    printf("%" PRIu64 "\n", (uint64_t)sum);
    free(a);
    free(b);
    free(c);
    return 0;
}
