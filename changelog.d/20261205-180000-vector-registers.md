type: Changed

**Vectors stay in registers in the release mode**: a `#simd` value of 16 bytes that a procedure keeps to itself lives in an xmm register across its loop, and 4-lane vectors use SSE too. Release loops of 4×i32 and 8×i16 vectors run about twice as fast.
