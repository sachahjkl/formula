#include "arena.h"
#include "system.h"

bool arena_create(Arena *arena, u64 reserved) {
    arena->base = system_reserve(reserved);
    arena->used = 0;
    arena->reserved = reserved;
    return arena->base != NULL;
}

void arena_destroy(Arena *arena) {
    if (arena->base != NULL) system_release(arena->base, arena->reserved);
    arena->base = NULL;
    arena->used = 0;
    arena->reserved = 0;
}

void arena_reset(Arena *arena) {
    // The pages stay; the next pushes zero what they take.
    arena->used = 0;
}

void *arena_push(Arena *arena, u64 size, u64 alignment) {
    u64 start = (arena->used + alignment - 1) & ~(alignment - 1);
    if (start + size > arena->reserved) fault_stop(__FILE__, __LINE__, "an arena is full");
    arena->used = start + size;
    u8 *memory = arena->base + start;
    memset(memory, 0, size);
    return memory;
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
