type: Fixed

**`transmute` between memory and vector or scalar types, and polymorphic default parameter constants**: `transmute` now reinterprets bytes cleanly across all same-size combinations of memory aggregates, `#simd` vectors, and scalars (fixing `[4]u32` to `#simd[4]u32` in BLAKE3's SSE2 path). Polymorphic procedures now keep each specialization's evaluated default constant on its own procedure type instead of overwriting a shared AST node across instantiations.
