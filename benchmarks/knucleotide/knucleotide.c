// Counts the substrings of length k of LENGTH random bases (A, C, G, T) for
// each k of SIZES, in hash tables with string keys: FNV-1a over the bytes of
// the key, open addressing with linear probing, a key compared byte by byte.
// The result is the sum over k of the counts of different keys, the sum of
// the greatest counts, and the counts of two fixed keys.
#include <inttypes.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define LENGTH 2000000

// A linear congruential generator of 64 bits (the constants of Knuth's MMIX),
// the same in the four languages.
static uint64_t random_state = 42;

static uint32_t random_next(void) {
    random_state = random_state * 6364136223846793005u + 1442695040888963407u;
    return (uint32_t)(random_state >> 32);
}

// An entry names its key by its start in the bases; a count of 0 marks an
// empty slot.
typedef struct {
    uint32_t start;
    uint32_t count;
} Entry;

typedef struct {
    Entry *entries;
    uint64_t mask;
    size_t k;
    const uint8_t *bases;
} Table;

static uint64_t hash_of(const uint8_t *key, size_t k) {
    uint64_t hash = 0xcbf29ce484222325u;
    for (size_t i = 0; i < k; i++) hash = (hash ^ key[i]) * 0x100000001b3u;
    return hash;
}

static Entry *slot_of(const Table *t, const uint8_t *key) {
    for (uint64_t slot = hash_of(key, t->k) & t->mask;; slot = (slot + 1) & t->mask) {
        Entry *e = &t->entries[slot];
        if (e->count == 0 || memcmp(t->bases + e->start, key, t->k) == 0) return e;
    }
}

int main(void) {
    static const char codes[4] = {'A', 'C', 'G', 'T'};
    uint8_t *bases = malloc(LENGTH);
    if (bases == NULL) return 1;
    for (size_t i = 0; i < LENGTH; i++) bases[i] = (uint8_t)codes[random_next() >> 30];

    static const size_t sizes[] = {1, 2, 3, 4, 6, 12, 18};
    static const char key12[] = "CGGGGCGCTCCT";
    static const char key18[] = "GCGGGGCGCTCCTCTCTA";
    uint64_t unique = 0;
    uint64_t greatest = 0;
    uint64_t found12 = 0;
    uint64_t found18 = 0;
    for (size_t s = 0; s < sizeof(sizes) / sizeof(sizes[0]); s++) {
        size_t k = sizes[s];
        // At least twice the slots of the keys that can exist.
        uint64_t keys = k < 11 ? (uint64_t)1 << (2 * k) : LENGTH;
        uint64_t slots = 1;
        while (slots < 2 * keys) slots <<= 1;
        Table t = {calloc(slots, sizeof(Entry)), slots - 1, k, bases};
        if (t.entries == NULL) return 1;
        uint64_t table_greatest = 0;
        for (size_t start = 0; start + k <= LENGTH; start++) {
            Entry *e = slot_of(&t, bases + start);
            if (e->count == 0) {
                e->start = (uint32_t)start;
                unique++;
            }
            e->count++;
            if (e->count > table_greatest) table_greatest = e->count;
        }
        greatest += table_greatest;
        if (k == 12) found12 = slot_of(&t, (const uint8_t *)key12)->count;
        if (k == 18) found18 = slot_of(&t, (const uint8_t *)key18)->count;
        free(t.entries);
    }
    printf("%" PRIu64 " %" PRIu64 " %" PRIu64 " %" PRIu64 "\n", unique, greatest, found12, found18);
    free(bases);
    return 0;
}
