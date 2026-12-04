#include "arena.h"
#include "system.h"
#if defined(FORMULA_SANITIZE)
void __asan_poison_memory_region(void const volatile *addr, u64 size);
void __asan_unpoison_memory_region(void const volatile *addr, u64 size);
#define ASAN_POISON_MEMORY_REGION(addr, size) __asan_poison_memory_region((addr), (size))
#define ASAN_UNPOISON_MEMORY_REGION(addr, size) __asan_unpoison_memory_region((addr), (size))
#endif

bool arena_create(Arena *arena, u64 reserved) {
    arena->base = system_reserve(reserved);
    arena->used = 0;
    arena->reserved = reserved;
    arena->touched = 0;
    arena->committed = 0;
    return arena->base != NULL;
}

void arena_destroy(Arena *arena) {
    if (arena->base != NULL) {
#if defined(FORMULA_SANITIZE)
        // Round up to the 8-byte ASan shadow granule so munmap never leaves
        // stale poison for a later mmap that reuses this address range.
        if (arena->touched > 0) ASAN_UNPOISON_MEMORY_REGION(arena->base, (arena->touched + 7) & ~(u64)7);
#endif
        system_release(arena->base, arena->reserved);
    }
    arena->base = NULL;
    arena->used = 0;
    arena->reserved = 0;
    arena->touched = 0;
    arena->committed = 0;
}

void arena_reset(Arena *arena) {
    // The pages stay; the next pushes zero what they take.
#if defined(FORMULA_SANITIZE)
    if (arena->base != NULL && arena->used > 0) ASAN_POISON_MEMORY_REGION(arena->base, (arena->used + 7) & ~(u64)7);
#endif
    arena->used = 0;
}

#if defined(_WIN32)
// Pre-commit small allocations (<= 64 KiB) so compiler-emitted struct copies
// never fault into VEH on uncommitted pages; sparse multi-megabyte tables stay
// demand-committed.
static void arena_commit_small(Arena *arena, u64 start, u64 size) {
    if (size <= ((u64)1 << 16)) {
        u64 chunk = (u64)1 << 16;
        u64 commit_start = start & ~(chunk - 1);
        u64 commit_end = (start + size + chunk - 1) & ~(chunk - 1);
        if (commit_end > arena->reserved) commit_end = arena->reserved;
        if (commit_end > arena->committed) {
            u64 from_commit = commit_start > arena->committed ? commit_start : arena->committed;
            if (commit_end > from_commit) system_commit(arena->base + from_commit, commit_end - from_commit);
            if (commit_start <= arena->committed) arena->committed = commit_end;
        }
    }
}
#endif

void *arena_push(Arena *arena, u64 size, u64 alignment) {
    u64 from = arena->used;
    u64 start = (from + alignment - 1) & ~(alignment - 1);
    if (start + size > arena->reserved) fault_stop(__FILE__, __LINE__, "an arena is full");
    arena->used = start + size;
    u8 *memory = arena->base + start;
#if defined(_WIN32)
    arena_commit_small(arena, start, size);
#endif
#if defined(FORMULA_SANITIZE)
    if (start + size > from) ASAN_UNPOISON_MEMORY_REGION(arena->base + from, (start + size) - from);
#endif
    // Only the bytes that an earlier push gave are set to zero again: a large
    // table that a phase reserves costs nothing until it is written. The
    // padding of the alignment too: a reader that copies a range of the arena
    // (a piece of rodata) must not take the bytes of an earlier push, which
    // depend on the schedule of the jobs.
    if (from < arena->touched) {
        u64 end = start + size < arena->touched ? start + size : arena->touched;
        memset(arena->base + from, 0, end - from);
    }
    if (start + size > arena->touched) arena->touched = start + size;
    return memory;
}

void *arena_push_uninitialized(Arena *arena, u64 size, u64 alignment) {
    u64 from = arena->used;
    u64 start = (from + alignment - 1) & ~(alignment - 1);
    if (start + size > arena->reserved) fault_stop(__FILE__, __LINE__, "an arena is full");
    arena->used = start + size;
#if defined(_WIN32)
    arena_commit_small(arena, start, size);
#endif
#if defined(FORMULA_SANITIZE)
    if (start + size > from) ASAN_UNPOISON_MEMORY_REGION(arena->base + from, (start + size) - from);
#endif
    if (start + size > arena->touched) arena->touched = start + size;
    return arena->base + start;
}

Temp temp_begin(Arena *arena) {
    Temp result = {arena, arena->used};
    return result;
}

void temp_end(Temp temp) {
#if defined(FORMULA_SANITIZE)
    if (temp.arena->base != NULL && temp.arena->used > temp.used) {
        u64 end = (temp.arena->used + 7) & ~(u64)7;
        ASAN_POISON_MEMORY_REGION(temp.arena->base + temp.used, end - temp.used);
    }
#endif
    temp.arena->used = temp.used;
}

bool thread_context_create(Thread_Context *context) {
    context->self = context;
    bool result = true;
    for (u32 i = 0; i < SCRATCH_COUNT; i++) {
        if (!arena_create(&context->scratch[i], (u64)1 << 36)) result = false;
    }
    return result;
}

void thread_context_select(Thread_Context *context) {
    context->self = context;
    system_thread_pointer_set(context);
}

Temp scratch_begin(Arena **conflicts, u32 conflict_count) {
    Thread_Context *selected_context = (Thread_Context *)system_thread_pointer();
    ASSERT(selected_context != NULL);
    Arena *chosen = NULL;
    for (u32 i = 0; i < SCRATCH_COUNT && chosen == NULL; i++) {
        Arena *candidate = &selected_context->scratch[i];
        bool conflicting = false;
        for (u32 j = 0; j < conflict_count; j++) {
            if (conflicts[j] == candidate) conflicting = true;
        }
        if (!conflicting) chosen = candidate;
    }
    ASSERT(chosen != NULL);
    Temp result = temp_begin(chosen);
    return result;
}

void u32_array_push(Arena *arena, U32_Array *array, u32 value) {
    if (array->count == array->capacity) {
        u32 capacity = array->capacity == 0 ? 16 : array->capacity * 2;
        u32 *items = ARENA_PUSH_ARRAY_UNINITIALIZED(arena, u32, capacity);
        if (array->count > 0) memcpy(items, array->items, sizeof(u32) * array->count);
        array->items = items;
        array->capacity = capacity;
    }
    array->items[array->count++] = value;
}

void speculation_reset(void) {
    ((Thread_Context *)system_thread_pointer())->speculation_failed = false;
}

void speculation_fail(void) {
    ((Thread_Context *)system_thread_pointer())->speculation_failed = true;
}

bool speculation_failed(void) {
    return ((Thread_Context *)system_thread_pointer())->speculation_failed;
}
