type: Fixed

**A type switch on a union handles each variant**: `switch v in s` with no case for a variant compiled, where `switch s` gave an error. It now says ``the switch on `Shape` does not handle each value``, with the variant that no case handles; add a case, a `case:`, or `#partial`.
