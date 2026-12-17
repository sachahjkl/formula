type: Changed

**Unroll short nested loops in release builds.** An inner loop can use the outer loop index to set its bounds. The compiler preserves the order of updates and floating-point operations.
