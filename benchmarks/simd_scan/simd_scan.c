// Byte scanning + array transform and reduction:
// measures clang auto-vectorization against Formula #simd / for #simd.
#include <inttypes.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>

#define BUFFER_BYTES (32 << 20)
#define SCAN_PASSES 4
#define ARRAY_LENGTH (4 << 20)
#define ARRAY_PASSES 8

static uint64_t random_state = 42;

static uint32_t random_next(void) {
    random_state = random_state * 6364136223846793005ULL + 1442695040888963407ULL;
    return (uint32_t)(random_state >> 32);
}

static uint64_t scan_delimiters(const uint8_t *data, int length) {
    uint64_t total_hits = 0;
    for (int index = 0; index < length; index++) {
        uint8_t ch = data[index];
        total_hits += (uint64_t)((ch == '\n') + (ch == ',') + (ch == ':') + (ch == ' '));
    }
    return total_hits;
}

static int64_t vector_transform_and_sum(const int32_t * __restrict left,
                                        const int32_t * __restrict right,
                                        int32_t * __restrict output,
                                        int count) {
    for (int index = 0; index < count; index++) {
        output[index] = (left[index] + right[index]) ^ 0x5A5A5A5A;
    }
    int64_t total = 0;
    for (int index = 0; index < count; index++) {
        total += (int64_t)output[index];
    }
    return total;
}

int main(void) {
    uint8_t *data = (uint8_t *)malloc(BUFFER_BYTES);
    if (data == NULL) return 1;
    static const uint8_t ALPHABET[16] = {'a', 'b', 'c', 'd', 'e', 'f', 'g', 'h', '0', '1', '2', '3', '\n', ',', ':', ' '};
    for (int index = 0; index < BUFFER_BYTES; index += 4) {
        uint32_t word = random_next();
        data[index] = ALPHABET[word & 15u];
        data[index + 1] = ALPHABET[(word >> 4) & 15u];
        data[index + 2] = ALPHABET[(word >> 8) & 15u];
        data[index + 3] = ALPHABET[(word >> 12) & 15u];
    }

    uint64_t scan_total = 0;
    for (int pass = 0; pass < SCAN_PASSES; pass++) {
        scan_total += scan_delimiters(data, BUFFER_BYTES);
    }

    int32_t *left = (int32_t *)malloc((size_t)ARRAY_LENGTH * sizeof(int32_t));
    int32_t *right = (int32_t *)malloc((size_t)ARRAY_LENGTH * sizeof(int32_t));
    int32_t *output = (int32_t *)malloc((size_t)ARRAY_LENGTH * sizeof(int32_t));
    if (left == NULL || right == NULL || output == NULL) return 1;
    for (int index = 0; index < ARRAY_LENGTH; index++) {
        left[index] = (int32_t)(random_next() & 0xFFFFu);
        right[index] = (int32_t)(random_next() & 0xFFFFu);
    }

    int64_t reduce_total = 0;
    for (int pass = 0; pass < ARRAY_PASSES; pass++) {
        left[pass] += pass;
        reduce_total += vector_transform_and_sum(left, right, output, ARRAY_LENGTH);
    }

    printf("%" PRIu64 "\n", scan_total ^ (uint64_t)reduce_total);
    free(output);
    free(right);
    free(left);
    free(data);
    return 0;
}
