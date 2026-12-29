type: Fixed

**Captures in fallible values**: The compiler preserves closure captures in both values of `or_else`. Explicit and named returns reject captures stored in record fields, including fields written through a known pointer.
