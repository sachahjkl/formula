type: Fixed

**Closure returns after calls**: The compiler accepts an unreachable return of a local closure after a helper with no normal exit, even without `-> !`.
