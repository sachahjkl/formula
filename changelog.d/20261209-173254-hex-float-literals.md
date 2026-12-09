type: Added

**`0h` float literals**: `0h3FF0_0000_0000_0000` gives the bits of an `f64` and `0h3FC00000` the bits of an `f32`, as in Odin, so a constant can name an exact float, a subnormal or a NaN with its payload.
