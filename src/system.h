// The calls of the system that the compiler makes. One file for each
// platform gives them: system_linux.c, and later system_modus.c.
#ifndef FORMULA_SYSTEM_H
#define FORMULA_SYSTEM_H

#include "base.h"

// Reserves a range of address space whose pages the system gives at their
// first write. Gives NULL when the system refuses.
void *system_reserve(u64 size);
void system_release(void *address, u64 size);

// Memory that holds code to run, for the in-memory runner of the tests:
// writable first, then each range gets its access.
void *system_code_memory(u64 size);
bool system_memory_protect(void *address, u64 size, bool execute, bool write);

// Reads a whole file into memory that the caller gives through the arena.
typedef struct Arena Arena;
bool system_file_read(Arena *arena, Text path, Text *content);

// Writes a whole file, and creates the folders of its path. An executable
// file gets the mode 0755, the others 0644.
bool system_file_write(Text path, Text content, bool executable);

// The names of the entries of a folder, in the order of their bytes.
bool system_folder_list(Arena *arena, Text path, Text **names, u32 *count);

void system_write(int stream, Text text);
// A clock for the measures only: no output of the compiler reads it.
u64 system_clock_nanoseconds(void);
void system_exit(int code);

#define SYSTEM_OUT 1
#define SYSTEM_ERROR 2

#endif
