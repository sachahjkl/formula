type: Fixed

**Strict `len()` type checking and `cstring` support**: `len()` now measures `cstring` values at compile time and runtime (returning `0` on `nil`), accepts `#simd` and `enum` types, and rejects structs, unions, scalars, enum values, multi-pointers (`[^]T`), and `nil` at compile time.
