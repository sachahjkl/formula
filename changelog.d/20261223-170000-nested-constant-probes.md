type: Fixed

**Nested constant probes.** Nested `compiles` and `is_constant` checks can share work while resolving the same constant. Each independent probe sees the current declarations and values.
