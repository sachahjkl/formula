type: Fixed

**Seed string and cstring conversions and equality**: The seed compiler now converts strings and cstrings with the correct pointer and length, keeps nil distinct from empty, truncates constant conversions at the first zero byte, compares cstrings by content, compares supported text aggregates field by field, and refuses conversion and aggregate forms outside its subset with explicit diagnostics.
