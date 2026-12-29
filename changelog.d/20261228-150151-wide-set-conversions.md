type: Fixed

**Conversions to 128-bit sets** keep both words of an integer or set in constants, `#run` and native code. Converting a `u128` value to a `bit_set` no longer stops compilation.
