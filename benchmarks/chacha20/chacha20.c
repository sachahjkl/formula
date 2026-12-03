// ChaCha20 16-register ARX quarter-round cipher over 64 MiB:
// stresses exact 16-register pressure, 32-bit rotates, loop unrolling, and inlining.
#include <inttypes.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>

#define BUFFER_BYTES (64 << 20)
#define BLOCK_COUNT (BUFFER_BYTES / 64)

static uint64_t random_state = 42;

static uint32_t random_next(void) {
    random_state = random_state * 6364136223846793005ULL + 1442695040888963407ULL;
    return (uint32_t)(random_state >> 32);
}

static inline uint32_t rotate_left_32(uint32_t value, unsigned shift) {
    return (value << shift) | (value >> (32 - shift));
}

static inline void quarter_round(uint32_t *a, uint32_t *b, uint32_t *c, uint32_t *d) {
    *a += *b; *d = rotate_left_32(*d ^ *a, 16);
    *c += *d; *b = rotate_left_32(*b ^ *c, 12);
    *a += *b; *d = rotate_left_32(*d ^ *a, 8);
    *c += *d; *b = rotate_left_32(*b ^ *c, 7);
}

static void chacha20_encrypt(const uint32_t key[8], const uint32_t nonce[3], uint32_t *buffer) {
    uint32_t c0 = 0x61707865u, c1 = 0x3320646eu, c2 = 0x79622d32u, c3 = 0x6b206574u;
    uint32_t k0 = key[0], k1 = key[1], k2 = key[2], k3 = key[3];
    uint32_t k4 = key[4], k5 = key[5], k6 = key[6], k7 = key[7];
    uint32_t n0 = nonce[0], n1 = nonce[1], n2 = nonce[2];

    for (int block = 0; block < BLOCK_COUNT; block++) {
        uint32_t counter = (uint32_t)block;
        uint32_t x0 = c0, x1 = c1, x2 = c2, x3 = c3;
        uint32_t x4 = k0, x5 = k1, x6 = k2, x7 = k3;
        uint32_t x8 = k4, x9 = k5, x10 = k6, x11 = k7;
        uint32_t x12 = counter, x13 = n0, x14 = n1, x15 = n2;

        for (int round = 0; round < 10; round++) {
            quarter_round(&x0, &x4, &x8, &x12);
            quarter_round(&x1, &x5, &x9, &x13);
            quarter_round(&x2, &x6, &x10, &x14);
            quarter_round(&x3, &x7, &x11, &x15);
            quarter_round(&x0, &x5, &x10, &x15);
            quarter_round(&x1, &x6, &x11, &x12);
            quarter_round(&x2, &x7, &x8, &x13);
            quarter_round(&x3, &x4, &x9, &x14);
        }

        size_t base = (size_t)block * 16u;
        buffer[base + 0] ^= x0 + c0;
        buffer[base + 1] ^= x1 + c1;
        buffer[base + 2] ^= x2 + c2;
        buffer[base + 3] ^= x3 + c3;
        buffer[base + 4] ^= x4 + k0;
        buffer[base + 5] ^= x5 + k1;
        buffer[base + 6] ^= x6 + k2;
        buffer[base + 7] ^= x7 + k3;
        buffer[base + 8] ^= x8 + k4;
        buffer[base + 9] ^= x9 + k5;
        buffer[base + 10] ^= x10 + k6;
        buffer[base + 11] ^= x11 + k7;
        buffer[base + 12] ^= x12 + counter;
        buffer[base + 13] ^= x13 + n0;
        buffer[base + 14] ^= x14 + n1;
        buffer[base + 15] ^= x15 + n2;
    }
}

int main(void) {
    int word_count = BUFFER_BYTES / 4;
    uint32_t *buffer = (uint32_t *)malloc((size_t)word_count * sizeof(uint32_t));
    if (buffer == NULL) return 1;
    uint32_t key[8];
    for (int index = 0; index < 8; index++) key[index] = random_next();
    uint32_t nonce[3];
    for (int index = 0; index < 3; index++) nonce[index] = random_next();
    for (int index = 0; index < word_count; index++) buffer[index] = random_next();

    chacha20_encrypt(key, nonce, buffer);

    uint64_t checksum = 0x9E3779B97F4A7C15ULL;
    for (int index = 0; index < word_count; index++) {
        checksum = (checksum * 1099511628211ULL) ^ (uint64_t)buffer[index];
    }
    printf("%" PRIu64 "\n", checksum);
    free(buffer);
    return 0;
}
