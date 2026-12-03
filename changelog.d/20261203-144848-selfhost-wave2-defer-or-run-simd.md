type: Added

**Self-hosting compiler Wave 2 parity (`selfhost/`)**: the Formula-in-Formula compiler now supports LIFO `defer` across nested scopes, loops, conditional branches, bare named returns, and early exits, `or_else`/`or_return`/`or_break`/`or_continue` error propagation, pure `#run` compile-time constant evaluation and `#assert`, and 128-bit SSE2 `#simd[N]T` vector arithmetic, bitwise operations, and lane indexing while keeping its Linux x86-64 `stage2 == stage3` fixed point (12 positive and 14 negative tests verified on `stage2`).
