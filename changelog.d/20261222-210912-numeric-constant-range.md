type: Fixed

**Check a constant before narrowing it.** The compiler checks the sign and both words of a large integer. It rejects implicit conversions outside the target range before rounding.
