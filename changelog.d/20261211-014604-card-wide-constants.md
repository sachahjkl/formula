type: Fixed

**`card` of a constant set of 16 bytes counts the elements of both of its halves.** Before, the constant fold counted the low half alone, so `#assert(card(S{100}) == 1)` of `S :: bit_set[0 ..< 128; u128]` failed.
