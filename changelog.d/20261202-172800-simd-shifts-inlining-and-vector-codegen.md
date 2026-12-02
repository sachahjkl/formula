type: Changed

**SSE2 uniform shifts, register-only SIMD extract/insert, `#force_inline`/polymorphic inlining, and `v128` load/copy forwarding**: Uniform `#simd` shifts lower to SSE2 `psll`/`psrl`/`psra`, `vector_extract`/`vector_insert` stay in SSE2 registers without stack store-forwarding stalls, `#force_inline` and small polymorphic helpers inline in `--release`, and 16-byte vector copies and loads forward as `v128`. On 32 MB of Modus BLAKE3, `--release` improved from 2,285 ms (14.0 MB/s, 3.79x slower than debug) to 79.9 ms (400.6 MB/s, 28.6x faster and 5.0x faster than debug).
