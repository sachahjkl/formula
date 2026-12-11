type: Fixed

**A named argument of a conversion or a builtin is an error at its name**: `int(value = 0)` and `len(value = text)` passed the check and stopped the compiler with an internal error.
