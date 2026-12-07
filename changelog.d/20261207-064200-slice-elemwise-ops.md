type: Added

**Element-wise numeric slice operations.** Added zero-allocation element-wise slice assignments (`dst = a + b`, `dst = a - b`, `dst = a * b`, `dst = a / b`, `dst = a * scalar`, `dst = scalar * a`, bitwise `&`/`|`/`~` on integer slices, and compound `dst += b`, `dst -= b`, `dst *= s`, etc.) with bounds-checked length validation, 4-wide SSE2 / 8-wide AVX2 SIMD loops plus scalar tails for 32-bit float and integer slices, and compile-time `#run` parity.
