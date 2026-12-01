type: Changed

**Unrolled vector loops**: a vectorised loop of the release mode runs 4 vectors a turn (8 f64 or 16 f32 elements), then 1 vector a turn, then the last elements one by one, with the same float bits and the same bounds traps. When a stored range is 16 to 63 bytes from another range of the loop, it runs 1 vector a turn. `benchmarks/matmul` falls from 140 M to 127 M user cycles, the cycles of C (128 M).
