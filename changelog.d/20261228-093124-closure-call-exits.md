type: Fixed

**Closure checks after ordinary calls**: The compiler checks straight-line sequences of ordinary calls without replaying the enclosing procedure for each call. If a call does not return, the check skips the rest of that path.
