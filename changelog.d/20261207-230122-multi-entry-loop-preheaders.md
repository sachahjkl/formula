type: Added

**Multi-entry loop preheaders in `--release`**: the optimizer inserts a dedicated preheader block before natural loops entered from multiple branches or diamonds, enabling loop-invariant code motion, bounds-check elimination, induction-variable strength reduction, auto-vectorization, and unrolling on those loops.
