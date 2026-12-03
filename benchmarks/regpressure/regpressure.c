// 24 simultaneous live scalar accumulators across nested loops and
// non-inlined helper calls: stresses spilling, live-range splitting,
// register coalescing, and caller-saved preservation across calls.
#include <inttypes.h>
#include <stdint.h>
#include <stdio.h>

#define OUTER_ROUNDS 1500000
#define INNER_STEPS 8

static uint64_t random_state = 42;

static uint32_t random_next(void) {
    random_state = random_state * 6364136223846793005ULL + 1442695040888963407ULL;
    return (uint32_t)(random_state >> 32);
}

static uint64_t next_u64(void) {
    uint64_t lo = (uint64_t)random_next();
    uint64_t hi = (uint64_t)random_next();
    return lo | (hi << 32);
}

static inline uint64_t rotate_left_64(uint64_t value, unsigned shift) {
    return (value << shift) | (value >> (64 - shift));
}

__attribute__((noinline))
static uint64_t mix_six(uint64_t a, uint64_t b, uint64_t c, uint64_t d, uint64_t e, uint64_t f) {
    uint64_t first = (a ^ rotate_left_64(b, 13)) * 0x9E3779B97F4A7C15ULL;
    uint64_t second = (c + rotate_left_64(d, 29)) ^ (e * 0xBF58476D1CE4E5B9ULL);
    uint64_t third = (first + second) ^ rotate_left_64(f, 41);
    return third ^ (third >> 27);
}

static uint64_t run_kernel(void) {
    uint64_t lane_0 = next_u64();
    uint64_t lane_1 = next_u64();
    uint64_t lane_2 = next_u64();
    uint64_t lane_3 = next_u64();
    uint64_t lane_4 = next_u64();
    uint64_t lane_5 = next_u64();
    uint64_t lane_6 = next_u64();
    uint64_t lane_7 = next_u64();
    uint64_t lane_8 = next_u64();
    uint64_t lane_9 = next_u64();
    uint64_t lane_10 = next_u64();
    uint64_t lane_11 = next_u64();
    uint64_t lane_12 = next_u64();
    uint64_t lane_13 = next_u64();
    uint64_t lane_14 = next_u64();
    uint64_t lane_15 = next_u64();
    uint64_t lane_16 = next_u64();
    uint64_t lane_17 = next_u64();
    uint64_t lane_18 = next_u64();
    uint64_t lane_19 = next_u64();
    uint64_t lane_20 = next_u64();
    uint64_t lane_21 = next_u64();
    uint64_t lane_22 = next_u64();
    uint64_t lane_23 = next_u64();

    for (int round = 0; round < OUTER_ROUNDS; round++) {
        uint64_t round_mask = (uint64_t)round * 0x9E3779B97F4A7C15ULL;
        for (int step = 0; step < INNER_STEPS; step++) {
            uint64_t step_bias = round_mask + (uint64_t)step * 17ULL;
            lane_0 = (lane_0 + lane_1 + step_bias) ^ rotate_left_64(lane_23, 7);
            lane_1 = (lane_1 + lane_2) ^ rotate_left_64(lane_0, 11);
            lane_2 = (lane_2 + lane_3) ^ rotate_left_64(lane_1, 13);
            lane_3 = (lane_3 + lane_4) ^ rotate_left_64(lane_2, 17);
            lane_4 = (lane_4 + lane_5) ^ rotate_left_64(lane_3, 19);
            lane_5 = (lane_5 + lane_6) ^ rotate_left_64(lane_4, 23);
            lane_6 = (lane_6 + lane_7) ^ rotate_left_64(lane_5, 29);
            lane_7 = (lane_7 + lane_8) ^ rotate_left_64(lane_6, 31);
            lane_8 = (lane_8 + lane_9) ^ rotate_left_64(lane_7, 37);
            lane_9 = (lane_9 + lane_10) ^ rotate_left_64(lane_8, 41);
            lane_10 = (lane_10 + lane_11) ^ rotate_left_64(lane_9, 43);
            lane_11 = (lane_11 + lane_12) ^ rotate_left_64(lane_10, 47);
            lane_12 = (lane_12 + lane_13) ^ rotate_left_64(lane_11, 53);
            lane_13 = (lane_13 + lane_14) ^ rotate_left_64(lane_12, 59);
            lane_14 = (lane_14 + lane_15) ^ rotate_left_64(lane_13, 5);
            lane_15 = (lane_15 + lane_16) ^ rotate_left_64(lane_14, 9);
            lane_16 = (lane_16 + lane_17) ^ rotate_left_64(lane_15, 15);
            lane_17 = (lane_17 + lane_18) ^ rotate_left_64(lane_16, 21);
            lane_18 = (lane_18 + lane_19) ^ rotate_left_64(lane_17, 25);
            lane_19 = (lane_19 + lane_20) ^ rotate_left_64(lane_18, 33);
            lane_20 = (lane_20 + lane_21) ^ rotate_left_64(lane_19, 39);
            lane_21 = (lane_21 + lane_22) ^ rotate_left_64(lane_20, 45);
            lane_22 = (lane_22 + lane_23) ^ rotate_left_64(lane_21, 51);
            lane_23 = (lane_23 + lane_0) ^ rotate_left_64(lane_22, 57);
        }
        if ((round & 15) == 0) {
            uint64_t mixed_a = mix_six(lane_0, lane_4, lane_8, lane_12, lane_16, lane_20);
            uint64_t mixed_b = mix_six(lane_1, lane_5, lane_9, lane_13, lane_17, lane_21);
            lane_2 ^= mixed_a;
            lane_3 += mixed_b;
            lane_14 ^= rotate_left_64(mixed_a + mixed_b, 19);
            lane_19 += mixed_a ^ mixed_b;
        }
    }

    uint64_t checksum = lane_0 ^ lane_1 ^ lane_2 ^ lane_3;
    checksum = (checksum * 0x9E3779B97F4A7C15ULL) + (lane_4 ^ lane_5 ^ lane_6 ^ lane_7);
    checksum = (checksum * 0xBF58476D1CE4E5B9ULL) ^ (lane_8 + lane_9 + lane_10 + lane_11);
    checksum = (checksum * 0x94D049BB133111EBULL) + (lane_12 ^ lane_13 ^ lane_14 ^ lane_15);
    checksum = (checksum * 0x9E3779B97F4A7C15ULL) ^ (lane_16 + lane_17 + lane_18 + lane_19);
    checksum = (checksum * 0xBF58476D1CE4E5B9ULL) + (lane_20 ^ lane_21 ^ lane_22 ^ lane_23);
    return checksum;
}

int main(void) {
    printf("%" PRIu64 "\n", run_kernel());
    return 0;
}
