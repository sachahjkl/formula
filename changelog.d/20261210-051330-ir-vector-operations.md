type: Changed

**`formula ir` shows the vector operations of the source**: the IR of the lowering holds one vector operation for a product of `#simd` vectors of any lane width and for `simd_lanes_eq` of 64-bit lanes, where it held the computation of each lane; the release IR computes each lane only where the processor of `--cpu` has no instruction for the operation. `formula --release ir` now optimizes for the `--cpu` level that it receives, as `formula build` does. A compiled program computes the same results.
