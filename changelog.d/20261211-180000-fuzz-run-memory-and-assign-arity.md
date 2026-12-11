type: Fixed

**Report `#run` out-of-bounds memory faults and reject extra RHS values in single-target assignments.** Invalid memory loads, stores, copies, and zeroes during `#run` (including under `#no_bounds_check`) now report a compile-time error instead of silently returning untyped, and single-target assignments with extra values (such as `x >>= 0, 127`) now report a checker error.
