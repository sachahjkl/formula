// A hash table with open addressing and linear probing: 2,000,000 random keys
// go into 4,194,304 slots, then 4,000,000 lookups (the same keys, then as
// many new keys). The checksum is the sum of the values found and the misses.
#include <inttypes.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>

#define KEYS 2000000
#define SLOT_BITS 22
#define SLOTS (1u << SLOT_BITS)

// A linear congruential generator of 64 bits (the constants of Knuth's MMIX),
// the same in the four languages.
static uint64_t random_state = 42;

static uint32_t random_next(void) {
    random_state = random_state * 6364136223846793005u + 1442695040888963407u;
    return (uint32_t)(random_state >> 32);
}

// A key of 0 marks an empty slot.
typedef struct {
    uint64_t *keys;
    uint64_t *values;
} Table;

// Fibonacci hashing: the high bits of the product with 2^64 / golden ratio.
static uint64_t slot_of(uint64_t key) {
    return (key * 0x9E3779B97F4A7C15u) >> (64 - SLOT_BITS);
}

static void insert(Table *t, uint64_t key, uint64_t value) {
    for (uint64_t slot = slot_of(key);; slot = (slot + 1) & (SLOTS - 1)) {
        uint64_t k = t->keys[slot];
        if (k == 0) {
            t->keys[slot] = key;
            t->values[slot] = value;
            return;
        }
        if (k == key) {
            t->values[slot] += value;
            return;
        }
    }
}

static bool find(const Table *t, uint64_t key, uint64_t *value) {
    for (uint64_t slot = slot_of(key);; slot = (slot + 1) & (SLOTS - 1)) {
        uint64_t k = t->keys[slot];
        if (k == key) {
            *value = t->values[slot];
            return true;
        }
        if (k == 0) return false;
    }
}

static uint64_t key_next(void) {
    uint64_t high = random_next();
    uint64_t low = random_next();
    return (high << 32 | low) | 1;
}

int main(void) {
    Table t = {calloc(SLOTS, sizeof(uint64_t)), calloc(SLOTS, sizeof(uint64_t))};
    if (t.keys == NULL || t.values == NULL) return 1;
    for (uint64_t i = 0; i < KEYS; i++) insert(&t, key_next(), i + 1);
    random_state = 42;
    uint64_t sum = 0;
    uint64_t misses = 0;
    for (int i = 0; i < 2 * KEYS; i++) {
        uint64_t value;
        if (find(&t, key_next(), &value)) {
            sum += value;
        } else {
            misses++;
        }
    }
    printf("%" PRIu64 "\n", sum + misses);
    free(t.keys);
    free(t.values);
    return 0;
}
