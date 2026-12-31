type: Fixed

**Bit set constant values**: The compiler can read a named constant that uses `transmute` from a bit set to a same-size little-endian integer. This also fixes arithmetic that uses the converted value.
