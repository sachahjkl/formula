type: Added

**Explain loop vectorization.** Add `#explain` to a procedure to see vector width, scalar tails, bounds checks and copies. Use `#assert_vectorized(amd64)` or `#assert_vectorized(arm64)` to require a vectorized loop on that architecture.
