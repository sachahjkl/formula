type: Changed

**`#simd` code takes the optimising path in release mode**: vectors of 16 bytes with lanes of every width, their literals and constants, vectors as parameters and results, and the SIMD builtins (compares, shifts, min, max, clamp, saturating arithmetic, abs, select, shuffle, extract, replace, reductions, `simd_extract_msbs`, `bits`) now compile through the IR. A program that runs `strings.index_byte`, `utf8.is_valid`, `utf8.rune_count` and `strings.count` over 32 MiB takes 41% fewer cycles.
