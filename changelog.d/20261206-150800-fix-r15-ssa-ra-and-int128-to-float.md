type: Fixed

**Preserve `R15` implicit context across calls in `--release` SSA register allocation and fix `i128`/`u128` to float conversions.** Non-leaf procedures compiled by the SSA backend no longer allocate `R15` when they make calls, preventing `context.user_ptr` corruption in callbacks such as `std:sort` comparators. Converting `i128` or `u128` to `f32`/`f64` now converts both 64-bit limbs instead of reinterpreting the low 64 bits.
