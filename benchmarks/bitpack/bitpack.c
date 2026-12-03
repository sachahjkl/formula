// Dense bit-stream packing/unpacking, unsigned LEB128 varint encode/decode,
// and bswap/popcnt/clz/ctz/rotate bit-twiddling: stresses bit instruction selection.
#include <inttypes.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>

#define VALUE_COUNT 4000000

static uint64_t random_state = 42;

static uint32_t random_next(void) {
    random_state = random_state * 6364136223846793005ULL + 1442695040888963407ULL;
    return (uint32_t)(random_state >> 32);
}

static inline uint64_t rotate_right_64(uint64_t value, unsigned amount) {
    return (value >> amount) | (value << (64 - amount));
}

static int encode_varints(const uint64_t *values, int count, uint8_t *encoded) {
    int cursor = 0;
    for (int index = 0; index < count; index++) {
        uint64_t remaining = values[index];
        for (;;) {
            uint8_t chunk = (uint8_t)(remaining & 0x7Fu);
            remaining >>= 7;
            if (remaining != 0) {
                encoded[cursor++] = (uint8_t)(chunk | 0x80u);
            } else {
                encoded[cursor++] = chunk;
                break;
            }
        }
    }
    return cursor;
}

static uint64_t decode_and_twiddle(const uint8_t *encoded, int encoded_size) {
    uint64_t checksum = 0x517CC1B727220A95ULL;
    int cursor = 0;
    while (cursor < encoded_size) {
        uint64_t value = 0;
        unsigned shift = 0;
        for (;;) {
            uint8_t chunk = encoded[cursor++];
            value |= (uint64_t)(chunk & 0x7Fu) << shift;
            if ((chunk & 0x80u) == 0) break;
            shift += 7;
        }
        uint64_t swapped = __builtin_bswap64(value);
        uint64_t ones = (uint64_t)__builtin_popcountll(value);
        uint64_t leading = value == 0 ? 64ULL : (uint64_t)__builtin_clzll(value);
        uint64_t trailing = value == 0 ? 64ULL : (uint64_t)__builtin_ctzll(value);
        uint64_t mixed = rotate_right_64(swapped ^ value, 17) + (ones << 12) + (leading << 6) + trailing;
        checksum = rotate_right_64(checksum ^ mixed, 13) + 0x9E3779B97F4A7C15ULL;
    }
    return checksum;
}

static uint64_t bitstream_roundtrip(const uint64_t *values, int count, uint64_t *packed) {
    unsigned bit_cursor = 0;
    int word_index = 0;
    uint64_t accumulator = 0;
    for (int index = 0; index < count; index++) {
        uint64_t field = values[index] & 0x1FFFFFULL;
        accumulator |= field << bit_cursor;
        bit_cursor += 21;
        if (bit_cursor >= 64) {
            packed[word_index++] = accumulator;
            bit_cursor -= 64;
            accumulator = bit_cursor > 0 ? (field >> (21 - bit_cursor)) : 0ULL;
        }
    }
    packed[word_index++] = accumulator;

    int read_index = 0;
    unsigned read_bit = 0;
    uint64_t current = packed[0];
    uint64_t checksum = 0;
    for (int index = 0; index < count; index++) {
        uint64_t extracted = 0;
        if (read_bit + 21 <= 64) {
            extracted = (current >> read_bit) & 0x1FFFFFULL;
            read_bit += 21;
            if (read_bit == 64 && read_index + 1 < word_index) {
                read_index++;
                current = packed[read_index];
                read_bit = 0;
            }
        } else {
            unsigned low_bits = 64 - read_bit;
            uint64_t low_part = current >> read_bit;
            read_index++;
            current = packed[read_index];
            read_bit = 21 - low_bits;
            extracted = (low_part | (current << low_bits)) & 0x1FFFFFULL;
        }
        checksum = (checksum * 31ULL) ^ extracted;
    }
    return checksum;
}

int main(void) {
    uint64_t *values = (uint64_t *)malloc((size_t)VALUE_COUNT * sizeof(uint64_t));
    uint8_t *encoded = (uint8_t *)malloc((size_t)VALUE_COUNT * 10u);
    uint64_t *packed = (uint64_t *)calloc((size_t)VALUE_COUNT, sizeof(uint64_t));
    if (values == NULL || encoded == NULL || packed == NULL) return 1;
    for (int index = 0; index < VALUE_COUNT; index++) {
        uint64_t low = (uint64_t)random_next();
        uint64_t high = (uint64_t)random_next();
        uint64_t full = low | (high << 32);
        unsigned width = (unsigned)((index & 7) * 7 + 7);
        values[index] = full >> (64 - width);
    }
    int encoded_size = encode_varints(values, VALUE_COUNT, encoded);
    uint64_t varint_hash = decode_and_twiddle(encoded, encoded_size);
    uint64_t packed_hash = bitstream_roundtrip(values, VALUE_COUNT, packed);
    printf("%" PRIu64 "\n", varint_hash ^ packed_hash);
    free(packed);
    free(encoded);
    free(values);
    return 0;
}
