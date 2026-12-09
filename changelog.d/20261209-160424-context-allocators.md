type: Changed

**The context has working allocators by default**: with `std:os`, `context.allocator` is the heap of the system and `context.temp_allocator` an arena of the thread, in every kind of output. `temp_allocator` is a base field of `Context` and replaces `temp`. A program without `std:os` sets its own with the new `#context_default name = value`. In a debug build, an allocation with no allocator stops with the reason instead of returning `.Invalid_Argument`.
