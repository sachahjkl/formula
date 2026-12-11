type: Fixed

**Discarded multi-value builtins and invalid conversions to `#simd` vectors.** Calling a multi-value builtin such as `intrinsics.overflow_mul` as a statement now compiles cleanly, and converting a `bit_set`, non-scalar value, or `#simd` vector of a different lane count to a `#simd` vector now reports a type error instead of stopping code generation.
