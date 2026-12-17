type: Added

**Fixed arena allocator**: Pass `memory.fixed_arena_allocator(&arena)` to a parser or renderer in a nonblocking scope. Allocation and resize stop at the current buffer, and A2012 tracks views across arena resets.
