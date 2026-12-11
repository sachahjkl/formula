type: Fixed

**`#run` gives the untyped branch of a ternary the type of the other branch**: where no type was expected, `(u8(value) if c else 200) + 100` gave 300 in `#run` and 44 in native code, and `intrinsics.overflow_mul` of such a ternary reported no overflow of its type.
