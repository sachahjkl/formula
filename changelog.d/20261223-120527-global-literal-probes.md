type: Fixed

**Compile-time execution in global array literals**: Probing a global with `compiles` or `is_constant` no longer delays a literal's `#run` until after a constant reads its effects.
