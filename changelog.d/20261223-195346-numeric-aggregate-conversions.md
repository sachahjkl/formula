type: Fixed

**Numeric conversions of aggregate data**: Formula reports E4020 at `T(value)` or `cast(T)value`, including conversions inside constant expressions. Previously, a program could read an address, a constant could silently take the wrong value, or compilation could stop with an internal error.
