type: Changed

**Release codegen for SIMD byte masks, float min/max, bit intrinsics, 128-bit multiplies, and spilled chains**: release builds emit SSE2 `pcmpeqb`/`pmovmskb` (`simd_scan` 5.62x to 0.59x of C), `minsd`/`maxsd`/`minss`/`maxss` (`ray_bvh` 1.79x to 1.12x), `bswap`/`bsf`/`bsr` (`bitpack` 1.89x to 1.23x), fused `mul` with left-constant and equal-constant phi folding (`bigint_mul` 3.07x to 1.75x), and spilled single-use `rax` chaining (`regpressure` 2.54x to 1.55x, `chacha20` 2.73x to 1.91x).
