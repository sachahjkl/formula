// Zero-copy branchy JSON tokenizer/scanner with escaped strings, signed integers,
// decimals/exponents, keywords, and nested structural tokens:
// stresses bounds-check elimination and branch layout.
#include <inttypes.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define OBJECT_COUNT 80000
#define SCAN_PASSES 4

static uint64_t random_state = 42;

static uint32_t random_next(void) {
    random_state = random_state * 6364136223846793005ULL + 1442695040888963407ULL;
    return (uint32_t)(random_state >> 32);
}

static void append_bytes(uint8_t *buffer, int *cursor, const char *text) {
    int pos = *cursor;
    size_t len = strlen(text);
    memcpy(buffer + pos, text, len);
    *cursor = pos + (int)len;
}

static void append_int(uint8_t *buffer, int *cursor, int64_t value) {
    uint8_t digits[24];
    int pos = *cursor;
    uint64_t magnitude = (uint64_t)value;
    if (value < 0) {
        buffer[pos++] = '-';
        magnitude = 0ULL - magnitude;
    }
    int count = 0;
    while (count == 0 || magnitude != 0) {
        digits[count++] = (uint8_t)('0' + (magnitude % 10ULL));
        magnitude /= 10ULL;
    }
    for (int index = 0; index < count; index++) {
        buffer[pos + index] = digits[count - 1 - index];
    }
    *cursor = pos + count;
}

static int build_document(uint8_t *buffer) {
    int cursor = 0;
    static const char *WORDS[8] = {
        "alpha",
        "beta\\\"quoted\\\"",
        "gamma\\\\slash",
        "delta\\nline",
        "epsilon\\u0041ok",
        "zeta_long_identifier_name",
        "eta",
        "theta\\tval",
    };
    append_bytes(buffer, &cursor, "{\"records\":[");
    for (int index = 0; index < OBJECT_COUNT; index++) {
        if (index > 0) append_bytes(buffer, &cursor, ",");
        uint32_t word = random_next();
        int64_t number = (int64_t)((int32_t)random_next() >> 10);
        int64_t frac = (int64_t)(word & 999u);
        append_bytes(buffer, &cursor, "{\"id\":");
        append_int(buffer, &cursor, (int64_t)index);
        append_bytes(buffer, &cursor, ",\"name\":\"");
        append_bytes(buffer, &cursor, WORDS[word & 7u]);
        append_bytes(buffer, &cursor, "\",\"score\":");
        append_int(buffer, &cursor, number);
        if ((word & 8u) != 0) {
            append_bytes(buffer, &cursor, ".");
            append_int(buffer, &cursor, frac);
        }
        append_bytes(buffer, &cursor, ",\"active\":");
        if ((word & 16u) != 0) {
            append_bytes(buffer, &cursor, "true");
        } else if ((word & 32u) != 0) {
            append_bytes(buffer, &cursor, "false");
        } else {
            append_bytes(buffer, &cursor, "null");
        }
        append_bytes(buffer, &cursor, ",\"tags\":[");
        append_int(buffer, &cursor, (int64_t)((word >> 6) & 63u));
        append_bytes(buffer, &cursor, ",");
        append_int(buffer, &cursor, (int64_t)((word >> 12) & 63u));
        append_bytes(buffer, &cursor, "]}");
    }
    append_bytes(buffer, &cursor, "]}");
    return cursor;
}

static uint64_t scan_json(const uint8_t *data, int length) {
    int cursor = 0;
    uint64_t tokens = 0;
    uint64_t string_bytes = 0;
    int64_t number_sum = 0;
    int64_t depth = 0;
    int64_t max_depth = 0;
    uint64_t checksum = 0x9E3779B97F4A7C15ULL;

    while (cursor < length) {
        uint8_t ch = data[cursor];
        if (ch == ' ' || ch == '\t' || ch == '\n' || ch == '\r') {
            cursor++;
            continue;
        }
        tokens++;
        if (ch == '{' || ch == '[') {
            depth++;
            if (depth > max_depth) max_depth = depth;
            checksum = (checksum * 31ULL) ^ (uint64_t)ch;
            cursor++;
        } else if (ch == '}' || ch == ']') {
            depth--;
            checksum = (checksum * 31ULL) ^ (uint64_t)ch;
            cursor++;
        } else if (ch == ':' || ch == ',') {
            cursor++;
        } else if (ch == '"') {
            cursor++;
            int start = cursor;
            while (cursor < length) {
                uint8_t inner = data[cursor];
                if (inner == '"') break;
                if (inner == '\\') {
                    cursor += 2;
                } else {
                    cursor++;
                }
            }
            uint64_t span = (uint64_t)(cursor - start);
            string_bytes += span;
            checksum = (checksum * 131ULL) + span;
            if (cursor < length) cursor++;
        } else if (ch == '-' || (ch >= '0' && ch <= '9')) {
            bool negative = false;
            if (ch == '-') {
                negative = true;
                cursor++;
            }
            int64_t value = 0;
            while (cursor < length) {
                uint8_t digit = data[cursor];
                if (digit < '0' || digit > '9') break;
                value = value * 10 + (int64_t)(digit - '0');
                cursor++;
            }
            if (cursor < length && data[cursor] == '.') {
                cursor++;
                while (cursor < length) {
                    uint8_t digit = data[cursor];
                    if (digit < '0' || digit > '9') break;
                    value = value * 3 + (int64_t)(digit - '0');
                    cursor++;
                }
            }
            if (negative) value = -value;
            number_sum += value;
            checksum ^= (uint64_t)value;
        } else if (ch == 't' && cursor + 4 <= length) {
            checksum += 1;
            cursor += 4;
        } else if (ch == 'f' && cursor + 5 <= length) {
            checksum += 2;
            cursor += 5;
        } else if (ch == 'n' && cursor + 4 <= length) {
            checksum += 3;
            cursor += 4;
        } else {
            cursor++;
        }
    }
    return checksum ^ tokens ^ (string_bytes << 17) ^ (uint64_t)number_sum ^ (uint64_t)max_depth;
}

int main(void) {
    uint8_t *buffer = (uint8_t *)malloc((size_t)OBJECT_COUNT * 160u);
    if (buffer == NULL) return 1;
    int length = build_document(buffer);
    uint64_t total = 0;
    for (int pass = 0; pass < SCAN_PASSES; pass++) {
        total = (total * 1099511628211ULL) ^ scan_json(buffer, length);
    }
    printf("%" PRIu64 "\n", total);
    free(buffer);
    return 0;
}
