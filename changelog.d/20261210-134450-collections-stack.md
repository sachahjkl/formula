type: Added

**`std:collections` has a `Stack`**: a list that grows at its end, whose first items live in a buffer of its owner, often an array in the frame of a walk, then in memory of an allocator (`stack_make`, `stack_push`, `stack_release`). A push that cannot grow returns false and leaves the stack as it was, and `stack_release` leaves the stack empty with no memory.
