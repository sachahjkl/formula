type: Fixed

**SIMD unaligned loads and runtime `type_is_*` lowering.** `intrinsics.unaligned_load`, `intrinsics.volatile_load`, and `read` now lower cleanly for `#simd` vectors stored in memory (such as `#simd[8]i32` on SSE2 or `#simd[8]u8`), and `intrinsics.type_is_*` predicates now lower to boolean constants in runtime expressions such as compound literals.
