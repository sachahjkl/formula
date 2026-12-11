type: Fixed

**A constant of a `bit_set` over `u128` has its value**: `X :: S{.A, .C}` of `S :: bit_set[R; u128]` had none, so `s := X` dropped the declaration of `s` with no error and `s: S = X` stopped the compiler with an internal error.
