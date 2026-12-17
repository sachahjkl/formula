type: Added

**Check filesystem access.** Mark a procedure with `@(no_filesystem)` to reject calls to `@(filesystem)` operations and calls with unknown effects.
The diagnostic shows a call path. This check is independent of `@(nonblocking)`.
