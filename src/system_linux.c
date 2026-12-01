#include "system.h"
#include "arena.h"

i64 system_call(i64 number, i64 a, i64 b, i64 c, i64 d, i64 e, i64 f);

enum {
    LINUX_READ = 0,
    LINUX_WRITE = 1,
    LINUX_OPEN = 2,
    LINUX_CLOSE = 3,
    LINUX_LSEEK = 8,
    LINUX_MMAP = 9,
    LINUX_MPROTECT = 10,
    LINUX_MUNMAP = 11,
    LINUX_CLOCK_GETTIME = 228,
    LINUX_EXIT_GROUP = 231,
};

enum {
    PROTECTION_READ = 1,
    PROTECTION_WRITE = 2,
    PROTECTION_EXECUTE = 4,
    MAP_PRIVATE = 0x02,
    MAP_ANONYMOUS = 0x20,
    MAP_NORESERVE = 0x4000,
    SEEK_END = 2,
    SEEK_SET = 0,
};

void *system_reserve(u64 size) {
    i64 address = system_call(LINUX_MMAP, 0, (i64)size, PROTECTION_READ | PROTECTION_WRITE,
                              MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0);
    if (address < 0 && address > -4096) return NULL;
    return (void *)address;
}

void system_release(void *address, u64 size) {
    system_call(LINUX_MUNMAP, (i64)address, (i64)size, 0, 0, 0, 0);
}

void *system_code_memory(u64 size) {
    i64 address = system_call(LINUX_MMAP, 0, (i64)size, PROTECTION_READ | PROTECTION_WRITE,
                              MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    if (address < 0 && address > -4096) return NULL;
    return (void *)address;
}

bool system_code_seal(void *address, u64 size) {
    return system_call(LINUX_MPROTECT, (i64)address, (i64)size, PROTECTION_READ | PROTECTION_EXECUTE, 0, 0, 0) == 0;
}

bool system_file_read(Arena *arena, Text path, Text *content) {
    char *name = arena_push(arena, path.count + 1, 1);
    memcpy(name, path.bytes, path.count);
    name[path.count] = 0;
    i64 file = system_call(LINUX_OPEN, (i64)name, 0, 0, 0, 0, 0);
    if (file < 0) return false;
    i64 size = system_call(LINUX_LSEEK, file, 0, SEEK_END, 0, 0, 0);
    if (size < 0 || system_call(LINUX_LSEEK, file, 0, SEEK_SET, 0, 0, 0) != 0) {
        system_call(LINUX_CLOSE, file, 0, 0, 0, 0, 0);
        return false;
    }
    // 64 bytes of zero after the end: the lexer reads past the last byte with
    // no check of the bound.
    u8 *bytes = arena_push(arena, (u64)size + 64, 64);
    i64 done = 0;
    while (done < size) {
        i64 count = system_call(LINUX_READ, file, (i64)(bytes + done), size - done, 0, 0, 0);
        if (count <= 0) {
            system_call(LINUX_CLOSE, file, 0, 0, 0, 0, 0);
            return false;
        }
        done += count;
    }
    memset(bytes + size, 0, 64);
    system_call(LINUX_CLOSE, file, 0, 0, 0, 0, 0);
    *content = (Text){bytes, (u64)size};
    return true;
}

void system_write(int stream, Text text) {
    u64 done = 0;
    while (done < text.count) {
        i64 count = system_call(LINUX_WRITE, stream, (i64)(text.bytes + done), (i64)(text.count - done), 0, 0, 0);
        if (count <= 0) return;
        done += (u64)count;
    }
}

u64 system_clock_nanoseconds(void) {
    i64 time[2] = {0, 0};
    // CLOCK_MONOTONIC: 1.
    system_call(LINUX_CLOCK_GETTIME, 1, (i64)time, 0, 0, 0, 0);
    return (u64)time[0] * 1000000000u + (u64)time[1];
}

void system_exit(int code) {
    system_call(LINUX_EXIT_GROUP, code, 0, 0, 0, 0, 0);
    for (;;) {
    }
}
