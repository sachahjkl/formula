type: Changed

**Faster release loops**: a record built by a compound literal and copied into a variable keeps its fields in registers, r10 holds values, the blocks of a loop follow each other, a load that a comparison reads becomes the memory operand of `cmp` (and a loop whose header is that test takes one branch a turn), and `u64(u32(x >> 32))` is one shift. `benchmarks/hash` falls from 568 M to 542 M user cycles and from 280 M to 245 M instructions; `benchmarks/sort` from 1,197 M to 998 M instructions, with the same cycles: its mispredicted branches bound it.
