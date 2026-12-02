// A tokenizer and a string search over SIZE bytes of generated text: words
// of 1 to 10 lowercase letters from a vocabulary of 1024, between spaces and
// newlines. One pass counts the lines and the words and sums the FNV-1a hash
// of each word; a second pass counts the places of a pattern. The result is
// the four counts.
#include <inttypes.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define SIZE (32 << 20)
#define VOCABULARY 1024
#define WORD_MAX 10

// A linear congruential generator of 64 bits (the constants of Knuth's MMIX),
// the same in the four languages.
static uint64_t random_state = 42;

static uint32_t random_next(void) {
    random_state = random_state * 6364136223846793005u + 1442695040888963407u;
    return (uint32_t)(random_state >> 32);
}

int main(void) {
    char vocabulary[VOCABULARY][WORD_MAX];
    int lengths[VOCABULARY];
    for (int w = 0; w < VOCABULARY; w++) {
        lengths[w] = 1 + (int)(random_next() % WORD_MAX);
        for (int i = 0; i < lengths[w]; i++) vocabulary[w][i] = (char)('a' + random_next() % 26);
    }
    uint8_t *text = malloc(SIZE);
    if (text == NULL) return 1;
    size_t size = 0;
    while (size + WORD_MAX + 1 <= SIZE) {
        int w = (int)(random_next() % VOCABULARY);
        memcpy(text + size, vocabulary[w], (size_t)lengths[w]);
        size += (size_t)lengths[w];
        text[size++] = random_next() % 12 == 0 ? '\n' : ' ';
    }

    uint64_t lines = 0;
    uint64_t words = 0;
    uint64_t hashes = 0;
    uint64_t hash = 0;
    int in_word = 0;
    for (size_t i = 0; i < size; i++) {
        uint8_t c = text[i];
        if (c >= 'a' && c <= 'z') {
            if (!in_word) {
                words++;
                hash = 0xcbf29ce484222325u;
                in_word = 1;
            }
            hash = (hash ^ c) * 0x100000001b3u;
        } else {
            if (in_word) {
                hashes += hash;
                in_word = 0;
            }
            if (c == '\n') lines++;
        }
    }
    if (in_word) hashes += hash;

    static const char pattern[] = "es t";
    size_t pattern_size = sizeof(pattern) - 1;
    uint64_t found = 0;
    for (size_t i = 0; i + pattern_size <= size; i++) {
        if (text[i] == pattern[0] && memcmp(text + i + 1, pattern + 1, pattern_size - 1) == 0) found++;
    }
    printf("%" PRIu64 " %" PRIu64 " %" PRIu64 " %" PRIu64 "\n", lines, words, hashes, found);
    free(text);
    return 0;
}
