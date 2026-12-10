type: Fixed

**`#run` calls an alias of a builtin or of an intrinsic**: a call of `lowest :: min` or of `twice_of :: intrinsics.simd_add` in compile-time code gave `` `#run` cannot call a value of the type `void` ``.
