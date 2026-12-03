// Multi-limb big integer multiplication and carry chains using unsigned __int128:
// stresses 128-bit mul/adc codegen in tight nested loops.
#include <inttypes.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>

#define LIMB_COUNT 64
#define PAIR_COUNT 64
#define ROUND_COUNT 8000

static uint64_t random_state = 42;

static uint32_t random_next(void) {
    random_state = random_state * 6364136223846793005ULL + 1442695040888963407ULL;
    return (uint32_t)(random_state >> 32);
}

static uint64_t next_u64(void) {
    uint64_t low = (uint64_t)random_next();
    uint64_t high = (uint64_t)random_next();
    return low | (high << 32);
}

typedef unsigned __int128 u128;

static void multiply_limbs(const uint64_t * __restrict left,
                           const uint64_t * __restrict right,
                           uint64_t * __restrict product) {
    for (int index = 0; index < LIMB_COUNT * 2; index++) {
        product[index] = 0;
    }
    for (int outer = 0; outer < LIMB_COUNT; outer++) {
        u128 factor = (u128)left[outer];
        u128 carry = 0;
        for (int inner = 0; inner < LIMB_COUNT; inner++) {
            u128 acc = (u128)product[outer + inner] + factor * (u128)right[inner] + carry;
            product[outer + inner] = (uint64_t)acc;
            carry = acc >> 64;
        }
        product[outer + LIMB_COUNT] = (uint64_t)carry;
    }
}

static void fold_back(const uint64_t * __restrict product, uint64_t * __restrict target, uint64_t salt) {
    u128 carry = (u128)salt;
    for (int index = 0; index < LIMB_COUNT; index++) {
        u128 acc = (u128)product[index] + (u128)product[index + LIMB_COUNT] + carry;
        target[index] = (uint64_t)acc;
        carry = acc >> 64;
    }
    target[0] += (uint64_t)carry;
}

int main(void) {
    uint64_t *left_pool = (uint64_t *)malloc((size_t)(PAIR_COUNT * LIMB_COUNT) * sizeof(uint64_t));
    uint64_t *right_pool = (uint64_t *)malloc((size_t)(PAIR_COUNT * LIMB_COUNT) * sizeof(uint64_t));
    uint64_t *product = (uint64_t *)malloc((size_t)(LIMB_COUNT * 2) * sizeof(uint64_t));
    if (!left_pool || !right_pool || !product) return 1;
    for (int index = 0; index < PAIR_COUNT * LIMB_COUNT; index++) {
        left_pool[index] = next_u64();
        right_pool[index] = next_u64();
    }

    for (int round = 0; round < ROUND_COUNT; round++) {
        int pair = round & (PAIR_COUNT - 1);
        int offset = pair * LIMB_COUNT;
        uint64_t *left = left_pool + offset;
        uint64_t *right = right_pool + offset;
        multiply_limbs(left, right, product);
        if ((round & 1) == 0) {
            fold_back(product, left, (uint64_t)(round + 1));
        } else {
            fold_back(product, right, (uint64_t)(round + 1));
        }
    }

    uint64_t checksum = 0x9E3779B97F4A7C15ULL;
    for (int index = 0; index < PAIR_COUNT * LIMB_COUNT; index++) {
        checksum = (checksum * 1099511628211ULL) ^ left_pool[index] ^ (right_pool[index] << 7);
    }
    printf("%" PRIu64 "\n", checksum);
    free(product);
    free(right_pool);
    free(left_pool);
    return 0;
}
