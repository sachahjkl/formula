type: Changed

**Faster release codegen for big-endian parsing, `#soa` vectorization, and slice operations.** Big-endian `read`/`write`, `bit_field` accesses, and conversions now lower directly into SSA with `bswap`/branchless `cmov`, `#soa[]` loops disambiguate disjoint columns for packed AVX2/FMA3 vectorization with zero runtime alias checks, and element-wise slice operations hoist loop pointers into registers with 2x unrolling (3.7x on `bitfield_packet`, 6.2x on `aosoa_particles`, 1.7x on `slice_simd_saxpy`).
