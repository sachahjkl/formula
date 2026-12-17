type: Fixed

**Check callback arguments separately for each caller.** A procedure with `@(no_filesystem)` can pass a known safe callback to a synchronous helper.
Another caller can pass a file operation to the same helper without affecting the first check.
