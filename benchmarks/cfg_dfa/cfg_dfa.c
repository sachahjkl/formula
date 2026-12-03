// Dense 16-state switch DFA with multi-exit inner scanning loops and
// bitset flag dispatch: stresses jump tables, phi lowering, and block layout.
#include <inttypes.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>

#define STREAM_LENGTH 24000000

static uint64_t random_state = 42;

static uint32_t random_next(void) {
    random_state = random_state * 6364136223846793005ULL + 1442695040888963407ULL;
    return (uint32_t)(random_state >> 32);
}

static uint64_t run_dfa(const uint8_t *stream, int length) {
    uint32_t state = 0;
    uint32_t flags = 0;
    uint64_t accepted = 0;
    uint64_t checksum = 0x9E3779B97F4A7C15ULL;
    int cursor = 0;

    while (cursor < length) {
        uint32_t token = (uint32_t)stream[cursor++];
        switch (state) {
        case 0:
            if (token < 8) {
                state = 1;
                flags |= (1u << token);
            } else if (token < 16) {
                state = 2;
            } else {
                state = token & 15u;
            }
            checksum = (checksum * 33ULL) + (uint64_t)token;
            break;
        case 1: {
            int steps = 0;
            while (cursor < length) {
                uint32_t next_token = (uint32_t)stream[cursor];
                if (next_token >= 24) break;
                cursor++;
                steps++;
                checksum = (checksum ^ (uint64_t)next_token) + 1ULL;
                if (next_token == 0 || steps == 6) break;
            }
            state = (uint32_t)((steps + (int)token) & 15);
            accepted += (uint64_t)steps;
            break;
        }
        case 2: {
            uint32_t mask = 1u << (token & 31u);
            if (flags & mask) {
                flags &= ~mask;
                state = 3;
                accepted += 2;
            } else {
                flags |= mask;
                state = 4;
            }
            break;
        }
        case 3:
            state = (token & 1u) == 0 ? 5u : 6u;
            checksum += (uint64_t)__builtin_popcount(flags) * (uint64_t)(token + 1u);
            break;
        case 4:
            if ((token & 3u) == 0) {
                state = 7;
            } else if ((token & 3u) == 1) {
                state = 8;
            } else if ((token & 3u) == 2) {
                state = 9;
            } else {
                state = 10;
            }
            checksum ^= (uint64_t)token << 4;
            break;
        case 5: {
            bool found = false;
            int limit = cursor + 8;
            if (limit > length) limit = length;
            while (cursor < limit) {
                uint32_t probe = (uint32_t)stream[cursor++];
                if ((probe & 7u) == (token & 7u)) {
                    found = true;
                    break;
                }
                if (probe == 31) break;
            }
            state = found ? 11u : 12u;
            if (found) accepted += 3;
            break;
        }
        case 6:
            flags |= 1u << ((token + 5u) & 31u);
            state = (token > 15u) ? 13u : 14u;
            checksum += (uint64_t)token * 7ULL;
            break;
        case 7:
            if (__builtin_popcount(flags) > 12) {
                flags = 0;
                accepted += 5;
                state = 0;
            } else {
                state = 15;
            }
            break;
        case 8:
            state = (token * 3u + 1u) & 15u;
            checksum = (checksum + (uint64_t)token) ^ (checksum >> 5);
            break;
        case 9:
            if (flags & (1u << (token & 15u))) {
                state = 10;
                checksum += 19ULL;
            } else {
                state = 1;
            }
            break;
        case 10: {
            uint64_t span = 0;
            while (cursor < length && span < 5) {
                uint32_t probe = (uint32_t)stream[cursor++];
                span++;
                if (probe == 15) {
                    accepted += 4;
                    break;
                }
                if (probe < 4) break;
                checksum += (uint64_t)probe;
            }
            state = (uint32_t)(((uint64_t)token + span) & 15ULL);
            break;
        }
        case 11:
            flags &= ~(1u << ((token + 3u) & 31u));
            state = 12;
            checksum = (checksum * 17ULL) ^ (uint64_t)token;
            break;
        case 12:
            state = (token < 10u) ? 13u : ((token < 22u) ? 14u : 15u);
            accepted += 1;
            break;
        case 13: {
            uint32_t mask = 1u << (token & 31u);
            if ((token & 1u) == 0 && (flags & mask) == 0) {
                flags |= mask;
                state = 0;
            } else {
                state = 2;
            }
            checksum += (uint64_t)token * 11ULL;
            break;
        }
        case 14:
            state = (token ^ 9u) & 15u;
            checksum ^= (uint64_t)__builtin_popcount(flags) << 2;
            break;
        case 15:
            accepted += (uint64_t)(token & 3u);
            state = (token + 7u) & 15u;
            checksum = (checksum + accepted) ^ (uint64_t)token;
            break;
        }
    }
    return checksum ^ (accepted * 0x9E3779B97F4A7C15ULL) ^ (uint64_t)flags;
}

int main(void) {
    uint8_t *stream = (uint8_t *)malloc(STREAM_LENGTH);
    if (stream == NULL) return 1;
    for (int index = 0; index < STREAM_LENGTH; index += 4) {
        uint32_t word = random_next();
        stream[index] = (uint8_t)(word & 31u);
        stream[index + 1] = (uint8_t)((word >> 8) & 31u);
        stream[index + 2] = (uint8_t)((word >> 16) & 31u);
        stream[index + 3] = (uint8_t)((word >> 24) & 31u);
    }
    printf("%" PRIu64 "\n", run_dfa(stream, STREAM_LENGTH));
    free(stream);
    return 0;
}
