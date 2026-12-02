#include "arena.h"
#include "system.h"

bool arena_create(Arena *arena, u64 reserved) {
    arena->base = system_reserve(reserved);
    arena->used = 0;
    arena->reserved = reserved;
    arena->committed = 0;
    arena->touched = 0;
    return arena->base != NULL;
}

void arena_destroy(Arena *arena) {
    if (arena->base != NULL) system_release(arena->base, arena->reserved);
    arena->base = NULL;
    arena->used = 0;
    arena->reserved = 0;
    arena->committed = 0;
}

void arena_reset(Arena *arena) {
    // The pages stay; the next pushes zero what they take.
    arena->used = 0;
}

static void arena_commit_to(Arena *arena, u64 end) {
    if (end > arena->committed) {
        u64 chunk = (u64)1 << 20;
        u64 target = (end + chunk - 1) & ~(chunk - 1);
        if (target > arena->reserved) target = arena->reserved;
        if (!system_commit(arena->base + arena->committed, target - arena->committed)) {
            fault_stop(__FILE__, __LINE__, "the system refused to commit arena memory");
        }
        arena->committed = target;
    }
}

void *arena_push(Arena *arena, u64 size, u64 alignment) {
    u64 from = arena->used;
    u64 start = (from + alignment - 1) & ~(alignment - 1);
    if (start + size > arena->reserved) fault_stop(__FILE__, __LINE__, "an arena is full");
    arena_commit_to(arena, start + size);
    arena->used = start + size;
    u8 *memory = arena->base + start;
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
    u64 start = (arena->used + alignment - 1) & ~(alignment - 1);
    if (start + size > arena->reserved) fault_stop(__FILE__, __LINE__, "an arena is full");
    arena_commit_to(arena, start + size);
    arena->used = start + size;
    if (start + size > arena->touched) arena->touched = start + size;
    return arena->base + start;
}

Temp temp_begin(Arena *arena) {
    Temp result = {arena, arena->used};
    return result;
}

void temp_end(Temp temp) {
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
        u32 capacity = array->capacity == 0 ? 64 : array->capacity * 2;
        u32 *items = ARENA_PUSH_ARRAY(arena, u32, capacity);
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
