type: Added

**Value-producing `switch` expressions**: `switch` now works in expression position for value switches, type switches (`switch v in u` and `switch &v in u`), pattern matching with guards, and tagless condition switches, with mandatory exhaustiveness, expected-type inference, and diverging arms (`return`, `break`, `continue`, `unreachable()`, `panic()`).
