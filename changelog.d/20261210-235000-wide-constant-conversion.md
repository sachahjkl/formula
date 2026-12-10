type: Fixed

**A conversion of a constant to `i128` or `u128` keeps its high bits**: `u128(1 << 100)` was 0 and `i128(0x0000_FFFF_FFFF_FFFF_0000_FFFF_FFFF_FF0F)` lost its high 64 bits in debug and release, while a declaration with the type and `#run` were right.
