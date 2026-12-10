type: Changed

**`!` takes a boolean only**: `bool`, `b8` to `b64`, a named boolean or an untyped boolean constant. On an integer, a float, a string, a pointer, a record, a vector or a call that gives two values, the check gives an error at the operand that names its type (`` `!` takes a boolean, not `Pair` ``), in a body and in each constant expression; before, `!5` was 0, `!` of a record passed in silence, and `!` of a vector or of a float constant stopped the build with an internal error.
