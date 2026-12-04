type: Changed

**Pure-Formula `--release` SROA, XMM allocation, and SSE2 lowering**: Added sound Scalar Replacement of Aggregates (non-escaping local structs up to 16 scalar leaves and local slices), Tier 0 XMM register allocation, direct SSE2 scalar float and `#simd` lowering (gated on `!no_simd`), rotate idiom recognition, and element-address GVN/LICM in `src/codegen/`, delivering a 3.17x geometric-mean speedup across 8 `bench/` workloads (0.84x–2.39x of `clang -O2`, 8/8 exact checksum parity) while keeping `stage2 == stage3` and `stage3_release == stage4_release` byte-exact.
