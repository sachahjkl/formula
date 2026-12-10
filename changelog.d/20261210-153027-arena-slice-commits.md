type: Fixed

**A slice from a reserved arena commits its pages**: `memory.arena_allocate_slice` and `memory.arena_allocate_slice_uninitialized` take a slice past the committed part of an arena of `os.arena_reserve`, as each other allocation does, and refuse only what the reservation cannot hold. On Windows, where such an arena commits in steps of 1 MiB, they refused a slice of 10 entries 8 bytes under a step of an arena of 4 GiB, and a compile failed with "the code generation failed".
