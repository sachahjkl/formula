// Small (<=16B) and large (>16B) value structs, struct returns,
// slice-of-structs, and aliasing pointer writes: stresses SROA,
// copy/load forwarding, and alias analysis.
#include <inttypes.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>

#define RECORD_COUNT 65536
#define PASS_COUNT 180

static uint64_t random_state = 42;

static uint32_t random_next(void) {
    random_state = random_state * 6364136223846793005ULL + 1442695040888963407ULL;
    return (uint32_t)(random_state >> 32);
}

typedef struct {
    uint64_t first;
    uint64_t second;
} Pair;

typedef struct {
    uint64_t alpha;
    uint64_t beta;
    uint64_t gamma;
    uint64_t delta;
} Block;

typedef struct {
    Pair pair;
    Block block;
} Record;

static Pair pair_advance(Pair input, uint64_t salt) {
    uint64_t left = (input.first + salt) ^ (input.second >> 7);
    uint64_t right = (input.second * 3ULL + left) ^ (salt << 5);
    Pair out = {left, right};
    return out;
}

static Block block_advance(Block input, Pair pair, uint64_t salt) {
    uint64_t a = (input.alpha + pair.first) ^ (input.delta >> 11);
    uint64_t b = (input.beta ^ pair.second) + (a << 3);
    uint64_t c = (input.gamma + b) ^ (salt * 0x9E3779B97F4A7C15ULL);
    uint64_t d = (input.delta ^ c) + (a >> 5);
    Block out = {a, b, c, d};
    return out;
}

__attribute__((noinline))
static uint64_t alias_update(Pair *left, Pair *right, uint64_t modifier) {
    uint64_t before = left->first;
    left->first = before + modifier;
    right->second = right->second ^ left->first;
    return left->first + right->first + right->second;
}

static uint64_t next_u64(void) {
    uint64_t low = (uint64_t)random_next();
    uint64_t high = (uint64_t)random_next();
    return low | (high << 32);
}

int main(void) {
    Record *records = (Record *)calloc(RECORD_COUNT, sizeof(Record));
    if (records == NULL) return 1;
    for (int index = 0; index < RECORD_COUNT; index++) {
        uint64_t a = next_u64();
        uint64_t b = next_u64();
        records[index].pair.first = a;
        records[index].pair.second = b;
        records[index].block.alpha = a ^ b;
        records[index].block.beta = a + b;
        records[index].block.gamma = a * 3ULL + 1ULL;
        records[index].block.delta = b * 5ULL + 7ULL;
    }

    uint64_t total = 0;
    for (int pass = 0; pass < PASS_COUNT; pass++) {
        uint64_t salt = (uint64_t)pass * 0x9E3779B97F4A7C15ULL + 13ULL;
        for (int index = 0; index < RECORD_COUNT; index++) {
            Record current = records[index];
            Pair next_pair = pair_advance(current.pair, salt + (uint64_t)index);
            Block next_block = block_advance(current.block, next_pair, salt);

            Block scratch = {
                next_block.alpha ^ next_pair.first,
                next_block.beta + next_pair.second,
                next_block.gamma ^ (next_block.alpha >> 9),
                next_block.delta + (next_block.beta >> 13),
            };
            records[index].pair = next_pair;
            records[index].block = scratch;

            if ((index & 7) == 0) {
                int partner = (((index + pass) & 3) == 0) ? index : ((index + 17) & (RECORD_COUNT - 1));
                total += alias_update(&records[index].pair, &records[partner].pair, scratch.alpha);
            }
        }
    }

    uint64_t checksum = total;
    for (int index = 0; index < RECORD_COUNT; index++) {
        Record entry = records[index];
        checksum = (checksum * 1099511628211ULL) ^ entry.pair.first ^ entry.pair.second;
        checksum = (checksum * 1099511628211ULL) ^ entry.block.alpha ^ entry.block.beta ^ entry.block.gamma ^ entry.block.delta;
    }
    printf("%" PRIu64 "\n", checksum);
    free(records);
    return 0;
}
