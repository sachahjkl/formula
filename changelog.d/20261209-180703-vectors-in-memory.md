type: Fixed

**The builtins and conversions of `#simd` vectors that are not 16 bytes**: `simd_extract_msbs` of an 8-byte vector gave wrong bits, `reduce` read only the first 16 bytes of a wider vector, and a conversion such as `cast(F4)ints` could keep the bits of the lanes; each builtin and each conversion now computes every lane, in both modes, and a vector of 16 bytes converts its lanes too.
