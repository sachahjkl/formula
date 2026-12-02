// LZ77 matching over SIZE bytes of generated text (words of a vocabulary of
// 4096): a hash of the next 4 bytes finds the last place with the same hash, in
// a window of 65,535 bytes; a match of 4 to 255 bytes gives a pair (distance,
// length), else the byte is a literal. The result is the count of literals,
// the count of matches and a checksum of the tokens.
#include <inttypes.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define SIZE (32 << 20)
#define VOCABULARY 4096
#define WORD_MAX 8
#define HASH_BITS 16
#define WINDOW 65535
#define MATCH_MIN 4
#define MATCH_MAX 255

// A linear congruential generator of 64 bits (the constants of Knuth's MMIX),
// the same in the four languages.
static uint64_t random_state = 42;

static uint32_t random_next(void) {
    random_state = random_state * 6364136223846793005u + 1442695040888963407u;
    return (uint32_t)(random_state >> 32);
}

static uint32_t hash_at(const uint8_t *data) {
    uint32_t word;
    memcpy(&word, data, sizeof(word));
    return (word * 2654435761u) >> (32 - HASH_BITS);
}

int main(void) {
    char vocabulary[VOCABULARY][WORD_MAX];
    int lengths[VOCABULARY];
    for (int w = 0; w < VOCABULARY; w++) {
        lengths[w] = 2 + (int)(random_next() % (WORD_MAX - 1));
        for (int i = 0; i < lengths[w]; i++) vocabulary[w][i] = (char)('a' + random_next() % 26);
    }
    uint8_t *data = malloc(SIZE);
    if (data == NULL) return 1;
    size_t size = 0;
    while (size + WORD_MAX + 1 <= SIZE) {
        int w = (int)(random_next() % VOCABULARY);
        memcpy(data + size, vocabulary[w], (size_t)lengths[w]);
        size += (size_t)lengths[w];
        data[size++] = ' ';
    }

    // The last place of each hash, plus 1: 0 marks no place.
    uint32_t *head = calloc(1u << HASH_BITS, sizeof(uint32_t));
    if (head == NULL) return 1;
    uint64_t literals = 0;
    uint64_t matches = 0;
    uint64_t checksum = 0;
    size_t i = 0;
    while (i + MATCH_MIN <= size) {
        uint32_t h = hash_at(data + i);
        size_t candidate = head[h];
        head[h] = (uint32_t)(i + 1);
        size_t length = 0;
        if (candidate != 0 && i - (candidate - 1) <= WINDOW) {
            const uint8_t *before = data + candidate - 1;
            size_t limit = size - i < MATCH_MAX ? size - i : MATCH_MAX;
            while (length < limit && before[length] == data[i + length]) length++;
        }
        if (length >= MATCH_MIN) {
            size_t distance = i - (candidate - 1);
            matches++;
            checksum = checksum * 31 + (distance << 8 | length);
            for (size_t j = i + 1; j < i + length && j + MATCH_MIN <= size; j++) head[hash_at(data + j)] = (uint32_t)(j + 1);
            i += length;
        } else {
            literals++;
            checksum = checksum * 31 + data[i];
            i++;
        }
    }
    for (; i < size; i++) {
        literals++;
        checksum = checksum * 31 + data[i];
    }
    printf("%" PRIu64 " %" PRIu64 " %" PRIu64 "\n", literals, matches, checksum);
    free(head);
    free(data);
    return 0;
}
