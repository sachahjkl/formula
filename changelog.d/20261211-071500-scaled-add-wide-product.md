type: Fixed

**A release build computes `y + c * x` on `u128` right when `c` is 6, 10, 12, 18, 20, 24, 36, 40 or 72**: the low half of the product was multiplied once more by 2, 4 or 8, so `3 + 72 * 3` gave 1731.
