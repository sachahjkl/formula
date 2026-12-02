// The procedures that a C compiler calls for copies and fills of memory. With
// no C library, the compiler gives them itself.
#include "base.h"

#if !defined(_WIN32)
void *memcpy(void *destination, const void *source, u64 count) {
    u8 *to = destination;
    const u8 *from = source;
    u64 i = 0;
    for (; i + 8 <= count; i += 8) *(u64 *)(to + i) = *(const u64 *)(from + i);
    for (; i < count; i++) to[i] = from[i];
    return destination;
}

void *memmove(void *destination, const void *source, u64 count) {
    u8 *to = destination;
    const u8 *from = source;
    if (to < from) {
        for (u64 i = 0; i < count; i++) to[i] = from[i];
    } else {
        for (u64 i = count; i > 0; i--) to[i - 1] = from[i - 1];
    }
    return destination;
}

void *memset(void *destination, int value, u64 count) {
    u8 *to = destination;
    u64 i = 0;
    // Eight bytes at a time where the address allows it.
    u64 word = (u64)(u8)value * 0x0101010101010101u;
    while (i < count && ((u64)(to + i) & 7) != 0) to[i++] = (u8)value;
    for (; i + 8 <= count; i += 8) *(u64 *)(to + i) = word;
    for (; i < count; i++) to[i] = (u8)value;
    return destination;
}

int memcmp(const void *a, const void *b, u64 count) {
    const u8 *x = a;
    const u8 *y = b;
    for (u64 i = 0; i < count; i++) {
        if (x[i] != y[i]) return x[i] < y[i] ? -1 : 1;
    }
    return 0;
}
#endif

bool text_equal(Text a, Text b) {
    return a.count == b.count && memcmp(a.bytes, b.bytes, a.count) == 0;
}

u32 text_hash(Text text) {
    // FNV-1a: one multiply for each byte, and the same value on each machine.
    u32 hash = 2166136261u;
    for (u64 i = 0; i < text.count; i++) hash = (hash ^ text.bytes[i]) * 16777619u;
    return hash;
}

Text text_of_c(const char *bytes) {
    u64 count = 0;
    while (bytes[count] != 0) count++;
    return (Text){(const u8 *)bytes, count};
}
