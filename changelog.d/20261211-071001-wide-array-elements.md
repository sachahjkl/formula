type: Fixed

**Arrays of 128-bit integers take the element-wise operators**: one scalar fills a `[5]u128`, and `+`, `*`, `<<`, `-`, `~` and the compound assignments compute each element, as for narrower integers; enumerated arrays take them too, and a compound shift of an array works, where each stopped the compiler with an internal error.
