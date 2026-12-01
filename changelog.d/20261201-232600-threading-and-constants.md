type: Changed

**Fewer instructions in release loops**: a branch on the flag that an inlined procedure returns (`value, ok := find(...); if ok {...}`) goes straight to its side from each return, equal 64-bit constants share one copy out of loops, `(x >> k) << k` is one `and`, the step of a loop counter stays in one register, and an operand in the frame is read by the instruction itself. `benchmarks/hash` falls from 245 M to 172 M instructions (C: 172 M) and from 539 M to 497 M user cycles (C: 488 M); `benchmarks/sort` from 998 M to 944 M instructions.
