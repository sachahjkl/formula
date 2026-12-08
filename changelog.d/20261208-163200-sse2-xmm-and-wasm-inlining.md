type: Changed

**Faster SSE2 SIMD and `wasm64p32` inlining.** Added pure-XMM SSE2 codegen for 128-bit `#simd` shifts, shuffles, and binary operations (including unary SIMD helper inlining) plus `#force_inline` and small-procedure inlining in the `wasm64p32` backend, cutting Modus browser-machine console boot time by 3.2×.
