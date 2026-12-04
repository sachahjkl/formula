type: Fixed

**128-bit `min`, `max`, `clamp`, and `abs` lowering**: fixed `min`, `max`, `clamp`, and `abs` on `i128` and `u128` values to compare and select the 128-bit operands instead of their stack slot addresses.
