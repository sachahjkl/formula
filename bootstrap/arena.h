// An arena: a reserved range of address space and a place in it. The
// compiler never frees one object; it resets an arena at the end of a phase.
#ifndef FORMULA_ARENA_H
#define FORMULA_ARENA_H

#include "base.h"

typedef struct Arena {
    u8 *base;
    u64 used;
    u64 reserved;
    // The bytes past this mark were never given: the system gives them as zero.
    u64 touched;
    // Contiguous prefix [0, committed) already backed by committed pages on Windows.
    u64 committed;
} Arena;

bool arena_create(Arena *arena, u64 reserved);
void arena_destroy(Arena *arena);
void arena_reset(Arena *arena);
// Zeroed memory: each record of the compiler is valid at zero.
void *arena_push(Arena *arena, u64 size, u64 alignment);
// The same with no zeroing: for an array whose writer sets each element it reads.
void *arena_push_uninitialized(Arena *arena, u64 size, u64 alignment);

#define ARENA_PUSH_ARRAY(arena, type, count) ((type *)arena_push((arena), sizeof(type) * (count), _Alignof(type)))
#define ARENA_PUSH_ARRAY_UNINITIALIZED(arena, type, count) ((type *)arena_push_uninitialized((arena), sizeof(type) * (count), _Alignof(type)))

// A growing array of u32 in an arena: it moves when it grows, so its users
// keep indexes into it, never addresses.
typedef struct U32_Array {
    u32 *items;
    u32 count;
    u32 capacity;
} U32_Array;

void u32_array_push(Arena *arena, U32_Array *array, u32 value);

// A mark in an arena: temp_end gives back each byte pushed after temp_begin.
typedef struct Temp {
    Arena *arena;
    u64 used;
} Temp;

Temp temp_begin(Arena *arena);
void temp_end(Temp temp);

// The scratch arenas of a thread, in the form of the RAD Debugger: a
// procedure takes one for its work and gives it back before it returns. The
// conflicts are the arenas that the caller passed down for results: the
// scratch arena is never one of them, so a result is never freed by the
// scratch of a callee.
#define SCRATCH_COUNT 2

typedef struct Thread_Context {
    // The address of the context itself: the thread pointer (fs) of its
    // thread points here, and scratch_begin reads it through fs:0.
    struct Thread_Context *self;
    Arena scratch[SCRATCH_COUNT];
    // The speculative check of a body on this thread met a write to shared
    // state (src/md/infrastructure/compiler_architecture.md, "The parallel check of bodies").
    bool speculation_failed;
    // The tables of the types that a speculation of this thread makes
    // (Types_Pending in types.h), or NULL.
    void *pending_types;
} Thread_Context;

// The compiler has no thread-local storage with no C library: each thread
// has its context as its thread pointer. The main thread selects its own;
// the job system gives each worker one at its start.
bool thread_context_create(Thread_Context *context);
void thread_context_select(Thread_Context *context);

Temp scratch_begin(Arena **conflicts, u32 conflict_count);

// The speculation of the calling thread: its reset, its failure, its state.
void speculation_reset(void);
void speculation_fail(void);
bool speculation_failed(void);
#define scratch_end(temp) temp_end(temp)

#endif
