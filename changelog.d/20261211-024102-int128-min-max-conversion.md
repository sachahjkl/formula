type: Fixed

**`min`, `max`, `clamp` and `abs` of 128-bit integers compare in the type of the call inside a conversion.** Native code compared `u128(max(x, 0))` of an `i128` x without a sign, so `u128(max(i128(-96), 0))` was 2^128 − 96 instead of 0.
