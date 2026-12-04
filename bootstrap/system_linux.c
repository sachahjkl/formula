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
    LINUX_IOCTL = 16,
    LINUX_MKDIR = 83,
    LINUX_READLINK = 89,
    LINUX_GETDENTS64 = 217,
    LINUX_CLOCK_GETTIME = 228,
    LINUX_EXIT_GROUP = 231,
    LINUX_ARCH_PRCTL = 158,
    LINUX_FUTEX = 202,
    LINUX_SCHED_GETAFFINITY = 204,
};

i64 system_thread_clone(i64 flags, u8 *stack_top, volatile u32 *parent_id, volatile u32 *child_id, void *tls, void (*procedure)(void *), void *argument);

enum {
    // The flags of a thread: one memory, one table of files, one thread group;
    // its thread pointer; its id at the start, and its clear and wake at its end.
    CLONE_THREAD_FLAGS = 0x100 | 0x200 | 0x400 | 0x800 | 0x10000 | 0x40000 | 0x80000 | 0x100000 | 0x200000,
    ARCH_SET_FS = 0x1002,
    FUTEX_WAIT = 0,
    FUTEX_WAIT_PRIVATE = 128,
    FUTEX_WAKE_PRIVATE = 129,
};

#if !defined(FORMULA_SANITIZE)
bool system_thread_start(System_Thread *thread, void (*procedure)(void *), void *argument, u8 *stack_top, void *thread_pointer) {
    thread->id = 1;
    i64 id = system_thread_clone(CLONE_THREAD_FLAGS, stack_top, &thread->id, &thread->id, thread_pointer, procedure, argument);
    bool result = id > 0;
    if (!result) thread->id = 0;
    return result;
}

void system_thread_join(System_Thread *thread) {
    // The system writes 0 to the id at the end of the thread and wakes the waiters.
    u32 id = thread->id;
    while (id != 0) {
        system_call(LINUX_FUTEX, (i64)&thread->id, FUTEX_WAIT, id, 0, 0, 0);
        id = thread->id;
    }
}
#endif

void system_wait(volatile u32 *address, u32 expected) {
    system_call(LINUX_FUTEX, (i64)address, FUTEX_WAIT_PRIVATE, expected, 0, 0, 0);
}

void system_wake(volatile u32 *address, u32 count) {
    system_call(LINUX_FUTEX, (i64)address, FUTEX_WAKE_PRIVATE, count, 0, 0, 0);
}

#if !defined(FORMULA_SANITIZE)
void system_thread_pointer_set(void *pointer) {
    system_call(LINUX_ARCH_PRCTL, ARCH_SET_FS, (i64)pointer, 0, 0, 0, 0);
}
#endif

u32 system_processor_count(void) {
    u64 mask[16] = {0};
    i64 bytes = system_call(LINUX_SCHED_GETAFFINITY, 0, sizeof(mask), (i64)mask, 0, 0, 0);
    u32 result = 0;
    for (i64 i = 0; i < bytes / 8 && i < 16; i++) {
        for (u64 bits = mask[i]; bits != 0; bits &= bits - 1) result++;
    }
    return result == 0 ? 1 : result;
}

enum {
    PROTECTION_READ = 1,
    PROTECTION_WRITE = 2,
    PROTECTION_EXECUTE = 4,
    MAP_PRIVATE = 0x02,
    MAP_ANONYMOUS = 0x20,
    MAP_NORESERVE = 0x4000,
    SEEK_END = 2,
    SEEK_SET = 0,
    LINUX_TCGETS = 0x5401,
};

bool system_stream_is_terminal(int stream) {
    u8 termios[64];
    bool result = system_call(LINUX_IOCTL, stream, LINUX_TCGETS, (i64)termios, 0, 0, 0) == 0;
    return result;
}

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

void *system_foreign_symbol(Text name) {
    (void)name;
    void *result = NULL;
    return result;
}

static i64 linux_shim_open(const u8 *path, i32 flags, u32 mode) { i64 r = system_call(2, (i64)path, flags, mode, 0, 0, 0); return r; }
static i64 linux_shim_close(i32 fd) { i64 r = system_call(3, fd, 0, 0, 0, 0, 0); return r; }
static i64 linux_shim_read(i32 fd, void *buf, u64 count) { i64 r = system_call(0, fd, (i64)buf, (i64)count, 0, 0, 0); return r; }
static i64 linux_shim_write(i32 fd, const void *buf, u64 count) { i64 r = system_call(1, fd, (i64)buf, (i64)count, 0, 0, 0); return r; }
static i64 linux_shim_lseek(i32 fd, i64 offset, i32 whence) { i64 r = system_call(8, fd, offset, whence, 0, 0, 0); return r; }
static i64 linux_shim_unlink(const u8 *path) { i64 r = system_call(87, (i64)path, 0, 0, 0, 0, 0); return r; }
static i64 linux_shim_mkdir(const u8 *path, u32 mode) { i64 r = system_call(83, (i64)path, mode, 0, 0, 0, 0); return r; }
static i64 linux_shim_ftruncate(i32 fd, i64 length) { i64 r = system_call(77, fd, length, 0, 0, 0, 0); return r; }
static i64 linux_shim_mmap(void *addr, u64 len, i32 prot, i32 flags, i32 fd, i64 off) { i64 r = system_call(9, (i64)addr, (i64)len, prot, flags, fd, off); return r; }
static i64 linux_shim_munmap(void *addr, u64 len) { i64 r = system_call(11, (i64)addr, (i64)len, 0, 0, 0, 0); return r; }
static i64 linux_shim_mprotect(void *addr, u64 len, i32 prot) { i64 r = system_call(10, (i64)addr, (i64)len, prot, 0, 0, 0); return r; }
static i64 linux_shim_clock_gettime(i32 clk, void *ts) { i64 r = system_call(228, clk, (i64)ts, 0, 0, 0, 0); return r; }
static i64 linux_shim_nanosleep(void *req, void *rem) { i64 r = system_call(35, (i64)req, (i64)rem, 0, 0, 0, 0); return r; }
static i64 linux_shim_pipe2(i32 *fds, i32 flags) { i64 r = system_call(293, (i64)fds, flags, 0, 0, 0, 0); return r; }
static i64 linux_shim_socket(i32 domain, i32 type, i32 proto) { i64 r = system_call(41, domain, type, proto, 0, 0, 0); return r; }
static i64 linux_shim_connect(i32 fd, void *addr, u32 len) { i64 r = system_call(42, fd, (i64)addr, len, 0, 0, 0); return r; }
static i64 linux_shim_bind(i32 fd, void *addr, u32 len) { i64 r = system_call(49, fd, (i64)addr, len, 0, 0, 0); return r; }
static i64 linux_shim_listen(i32 fd, i32 backlog) { i64 r = system_call(50, fd, backlog, 0, 0, 0, 0); return r; }
static i64 linux_shim_accept4(i32 fd, void *addr, u32 *len, i32 flags) { i64 r = system_call(288, fd, (i64)addr, (i64)len, flags, 0, 0); return r; }
static i64 linux_shim_poll(void *fds, u64 nfds, i32 timeout) { i64 r = system_call(7, (i64)fds, (i64)nfds, timeout, 0, 0, 0); return r; }
static i64 linux_shim_ioctl(i32 fd, u64 req, u64 arg) { i64 r = system_call(16, fd, (i64)req, (i64)arg, 0, 0, 0); return r; }
static i64 linux_shim_fcntl(i32 fd, i32 cmd, u64 arg) { i64 r = system_call(72, fd, cmd, (i64)arg, 0, 0, 0); return r; }
static void linux_shim_exit(i32 code) { system_call(231, code, 0, 0, 0, 0, 0); }
static i64 linux_shim_getpid(void) { i64 r = system_call(39, 0, 0, 0, 0, 0, 0); return r; }

void system_linux_slots_bind(void *table) {
    u64 shims[24] = {
        (u64)linux_shim_open,
        (u64)linux_shim_close,
        (u64)linux_shim_read,
        (u64)linux_shim_write,
        (u64)linux_shim_lseek,
        (u64)linux_shim_unlink,
        (u64)linux_shim_mkdir,
        (u64)linux_shim_ftruncate,
        (u64)linux_shim_mmap,
        (u64)linux_shim_munmap,
        (u64)linux_shim_mprotect,
        (u64)linux_shim_clock_gettime,
        (u64)linux_shim_nanosleep,
        (u64)linux_shim_pipe2,
        (u64)linux_shim_socket,
        (u64)linux_shim_connect,
        (u64)linux_shim_bind,
        (u64)linux_shim_listen,
        (u64)linux_shim_accept4,
        (u64)linux_shim_poll,
        (u64)linux_shim_ioctl,
        (u64)linux_shim_fcntl,
        (u64)linux_shim_exit,
        (u64)linux_shim_getpid,
    };
    memcpy(table, shims, sizeof(shims));
}

u64 system_executable_path(u8 *bytes, u64 capacity) {
    i64 count = system_call(LINUX_READLINK, (i64)"/proc/self/exe", (i64)bytes, (i64)capacity, 0, 0, 0);
    u64 result = count > 0 && (u64)count < capacity ? (u64)count : 0;
    return result;
}

bool system_directory_exists(Text path) {
    bool result = false;
    if (path.count > 0 && path.count < 4096) {
        char name[4096];
        memcpy(name, path.bytes, path.count);
        name[path.count] = 0;
        // O_RDONLY | O_DIRECTORY
        i64 folder = system_call(LINUX_OPEN, (i64)name, 0x10000, 0, 0, 0, 0);
        if (folder >= 0) {
            system_call(LINUX_CLOSE, folder, 0, 0, 0, 0, 0);
            result = true;
        }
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

#if !defined(FORMULA_SANITIZE)
void system_exit(int code) {
    system_call(LINUX_EXIT_GROUP, code, 0, 0, 0, 0, 0);
    for (;;) {
    }
}
#endif
