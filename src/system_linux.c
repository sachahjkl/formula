#include "system.h"
#include "arena.h"

i64 system_call(i64 number, i64 a, i64 b, i64 c, i64 d, i64 e, i64 f);

enum {
    LINUX_READ = 0,
    LINUX_WRITE = 1,
    LINUX_OPEN = 2,
    LINUX_CLOSE = 3,
    LINUX_POLL = 7,
    LINUX_LSEEK = 8,
    LINUX_MMAP = 9,
    LINUX_MPROTECT = 10,
    LINUX_MUNMAP = 11,
    LINUX_MKDIR = 83,
    LINUX_GETDENTS64 = 217,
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

bool system_memory_protect(void *address, u64 size, bool execute, bool write) {
    bool result = true;
    if (size > 0) {
        i64 protection = PROTECTION_READ | (execute ? PROTECTION_EXECUTE : 0) | (write ? PROTECTION_WRITE : 0);
        result = system_call(LINUX_MPROTECT, (i64)address, (i64)size, protection, 0, 0, 0) == 0;
    }
    return result;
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

bool system_file_write(Text path, Text content, bool executable) {
    char name[4096];
    bool result = path.count < sizeof(name);
    if (result) {
        memcpy(name, path.bytes, path.count);
        name[path.count] = 0;
        // The folders of the path, from the first: an existing one is no fault.
        for (u64 i = 1; i < path.count; i++) {
            if (name[i] == '/') {
                name[i] = 0;
                system_call(LINUX_MKDIR, (i64)name, 0755, 0, 0, 0, 0);
                name[i] = '/';
            }
        }
        // O_WRONLY | O_CREAT | O_TRUNC
        i64 file = system_call(LINUX_OPEN, (i64)name, 0x1 | 0x40 | 0x200, executable ? 0755 : 0644, 0, 0, 0);
        result = file >= 0;
        u64 done = 0;
        while (result && done < content.count) {
            i64 count = system_call(LINUX_WRITE, file, (i64)(content.bytes + done), (i64)(content.count - done), 0, 0, 0);
            if (count > 0) done += (u64)count;
            else if (count != -4) result = false;
        }
        if (file >= 0) system_call(LINUX_CLOSE, file, 0, 0, 0, 0, 0);
    }
    return result;
}

bool system_folder_list(Arena *arena, Text path, Text **names, u32 *count) {
    char *name = arena_push(arena, path.count + 1, 1);
    memcpy(name, path.bytes, path.count);
    // O_RDONLY | O_DIRECTORY
    i64 folder = system_call(LINUX_OPEN, (i64)name, 0x10000, 0, 0, 0, 0);
    if (folder < 0) return false;
    u32 capacity = 64;
    Text *list = ARENA_PUSH_ARRAY(arena, Text, capacity);
    u32 found = 0;
    u8 buffer[8192];
    for (;;) {
        i64 size = system_call(LINUX_GETDENTS64, folder, (i64)buffer, sizeof(buffer), 0, 0, 0);
        if (size < 0) {
            system_call(LINUX_CLOSE, folder, 0, 0, 0, 0, 0);
            return false;
        }
        if (size == 0) break;
        for (i64 at = 0; at < size;) {
            // struct linux_dirent64: inode (8), offset (8), record length (2), type (1), name.
            u16 length;
            memcpy(&length, buffer + at + 16, 2);
            Text entry = text_of_c((const char *)(buffer + at + 19));
            if (!text_equal(entry, TEXT(".")) && !text_equal(entry, TEXT(".."))) {
                if (found == capacity) {
                    Text *larger = ARENA_PUSH_ARRAY(arena, Text, capacity * 2);
                    memcpy(larger, list, sizeof(Text) * capacity);
                    list = larger;
                    capacity *= 2;
                }
                u8 *copy = arena_push(arena, entry.count, 1);
                memcpy(copy, entry.bytes, entry.count);
                list[found++] = (Text){copy, entry.count};
            }
            at += length;
        }
    }
    system_call(LINUX_CLOSE, folder, 0, 0, 0, 0, 0);
    // The order of the system is not the order of the names.
    for (u32 i = 1; i < found; i++) {
        Text key = list[i];
        u32 j = i;
        while (j > 0) {
            Text other = list[j - 1];
            u64 shorter = other.count < key.count ? other.count : key.count;
            int order = memcmp(other.bytes, key.bytes, shorter);
            if (order < 0 || (order == 0 && other.count <= key.count)) break;
            list[j] = other;
            j--;
        }
        list[j] = key;
    }
    *names = list;
    *count = found;
    return true;
}

// A write to a pipe that the reader drains slowly: an interrupted write
// starts again, and a full pipe that does not block is waited for. A stop at
// either would lose the output, and the output of the compiler is its result.
void system_write(int stream, Text text) {
    u64 done = 0;
    bool failed = false;
    while (done < text.count && !failed) {
        i64 count = system_call(LINUX_WRITE, stream, (i64)(text.bytes + done), (i64)(text.count - done), 0, 0, 0);
        if (count > 0) {
            done += (u64)count;
        } else if (count == -11) {
            // EAGAIN: wait until the pipe takes bytes. struct pollfd: fd, events POLLOUT (4), revents.
            i32 poll_record[2] = {stream, 4};
            system_call(LINUX_POLL, (i64)poll_record, 1, -1, 0, 0, 0);
        } else if (count != -4) {
            // EINTR (-4) starts again; any other error ends the output.
            failed = true;
        }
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
