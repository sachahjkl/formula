type: Fixed

**A slice of a constant string joins with `+` at compile time**: `"abcdefghic"[:8] + " c"` and `WORD[2:5]` are constants, where the compiler stopped with an internal error. `+` of a string variable is now an error of the check, as no operator allocates; it was an internal error of the compiler.
