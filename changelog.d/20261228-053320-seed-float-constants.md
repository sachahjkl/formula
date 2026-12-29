type: Fixed

**Bootstrap conversions agree with the compiler.** The seed now rounds each word of a large integer before adding them as `f64` values. It rejects implicit conversions above the finite range of `f32`, including the first integer above that limit.
