type: Fixed

**Compile-time `len(...)` of slice constants.** `len(SLICE_CONST)` on a module-level slice constant (such as `BYTES :: #run make_bytes()`) now folds to the actual slice length instead of `0`.
