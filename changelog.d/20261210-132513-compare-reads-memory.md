type: Changed

**Faster code for comparisons of loaded values in release**: a comparison reads the value from memory in the same instruction (`cmp r11d, [r10 + r8 * 4]`) instead of loading it first, and a comparison of 32 bits takes any `u32` constant as an immediate; `sort` runs 6.8% fewer instructions, `knucleotide` 3.1% fewer, and the release code of the compiler is 0.87% smaller.
