// The calls of the system that the compiler makes. One file for each
// platform gives them: system_linux.c, and later system_modus.c.
#ifndef FORMULA_SYSTEM_H
#define FORMULA_SYSTEM_H

#include "base.h"

// Reserves a range of address space whose pages the system gives at their
// first write. Gives NULL when the system refuses.
void *system_reserve(u64 size);
void system_release(void *address, u64 size);
#if defined(_WIN32)
void system_commit(void *address, u64 size);
#endif

// Memory that holds code to run, for the in-memory runner of the tests:
// writable first, then each range gets its access.
void *system_code_memory(u64 size);
bool system_memory_protect(void *address, u64 size, bool execute, bool write);
// Resolves a dynamic foreign symbol (Windows DLL exports under --impure #run), or NULL.
void *system_foreign_symbol(Text name);
// Binds the 24 Linux x86-64 syscall shims into std:sys/linux's `linux_slots` table.
void system_linux_slots_bind(void *table);

// Reads a whole file into memory that the caller gives through the arena.
typedef struct Arena Arena;
bool system_file_read(Arena *arena, Text path, Text *content);
// The path of the running executable in bytes: its length, or 0.
u64 system_executable_path(u8 *bytes, u64 capacity);
// Whether a folder exists at path.
bool system_directory_exists(Text path);

// Writes a whole file, and creates the folders of its path. An executable
// file gets the mode 0755, the others 0644.
bool system_file_write(Text path, Text content, bool executable);

// The names of the entries of a folder, in the order of their bytes.
bool system_folder_list(Arena *arena, Text path, Text **names, u32 *count);

// Threads that share the memory of the compiler. The id is 0 when the thread
// has ended: the system clears it at the end of the thread.
typedef struct System_Thread {
    volatile u32 id;
} System_Thread;

// Starts the procedure with the argument on a new thread, with its stack and
// its thread pointer (the first word of the block is the block's address).
bool system_thread_start(System_Thread *thread, void (*procedure)(void *), void *argument, u8 *stack_top, void *thread_pointer);
void system_thread_join(System_Thread *thread);
// Waits while the u32 at the address holds the expected value; wakes up to
// count waiters on the address. One process: private futexes on Linux.
void system_wait(volatile u32 *address, u32 expected);
void system_wake(volatile u32 *address, u32 count);
// Adds to the u32 at the address at once for all threads; the value before.
u32 system_atomic_add(volatile u32 *address, u32 value);
// The thread pointer of the calling thread, and its change for the main thread.
void *system_thread_pointer(void);
void system_thread_pointer_set(void *pointer);
// The processors that the compiler may use.
u32 system_processor_count(void);

void system_write(int stream, Text text);
// Whether the stream is connected to an interactive terminal (enables virtual
// terminal sequences on Windows consoles).
bool system_stream_is_terminal(int stream);
// A clock for the measures only: no output of the compiler reads it.
u64 system_clock_nanoseconds(void);
void system_exit(int code);

#define SYSTEM_OUT 1
#define SYSTEM_ERROR 2

#endif
