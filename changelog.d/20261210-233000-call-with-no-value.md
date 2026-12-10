type: Fixed

**A call that gives no value is an error where a value is needed**: `value & nothing()`, `take(nothing())` or `x = nothing()` passed the check, then computed with whatever the call left, and `value & atomic_store_explicit(...)` crashed the build; now the check says `` `nothing` gives no value: call it as a statement `` at the callee.
