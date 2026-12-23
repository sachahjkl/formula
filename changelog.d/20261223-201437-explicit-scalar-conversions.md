type: Fixed

**Both conversion forms now reject invalid scalar conversions.** The compiler reports a non-boolean operand of `cast(bool)` and rejects aggregate or closure storage as a number or pointer. Strings still convert to `cstring`.
