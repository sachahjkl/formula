type: Fixed

**A conversion takes one value**: `i64()` passed the check and stopped the build with an internal error, and `u8(1, 2)` dropped its second value in silence; now both are errors at the type: `` a conversion to `i64` takes one value ``.
