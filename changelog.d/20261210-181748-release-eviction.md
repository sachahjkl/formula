type: Changed

**A release build keeps a value used everywhere in its register**: the register allocator of a release build compares two rules of eviction and keeps the allocation that sends less to the frame, so a short loop no longer sends a value used across a whole procedure to the frame. The compiler checks `src/driver` with 0.67 % fewer instructions, and the benchmark `words` runs 5 % fewer; no benchmark loses. A release build of the compiler costs 0.26 % more instructions; a debug build allocates as before.
