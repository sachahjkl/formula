// An arena: a reserved range of address space and a place in it. The
// compiler never frees one object; it resets an arena at the end of a phase.
#ifndef FORMULA_ARENA_H
#define FORMULA_ARENA_H

#include "base.h"

typedef struct Arena {
    u8 *base;
    u64 used;
    u64 reserved;
} Arena;

bool arena_create(Arena *arena, u64 reserved);
void arena_destroy(Arena *arena);
void arena_reset(Arena *arena);
// Zeroed memory: each record of the compiler is valid at zero.
void *arena_push(Arena *arena, u64 size, u64 alignment);

#define ARENA_PUSH_ARRAY(arena, type, count) ((type *)arena_push((arena), sizeof(type) * (count), _Alignof(type)))

// A growing array of u32 in an arena: it moves when it grows, so its users
// keep indexes into it, never addresses.
typedef struct U32_Array {
    u32 *items;
    u32 count;
    u32 capacity;
} U32_Array;

void u32_array_push(Arena *arena, U32_Array *array, u32 value);

#endif
