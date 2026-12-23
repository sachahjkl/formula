type: Fixed

**Local storage during compilation**: An early `#run` no longer causes false errors for `@(static)` and `@(thread_local)` locals. Build programs no longer receive these locals as module declarations.
