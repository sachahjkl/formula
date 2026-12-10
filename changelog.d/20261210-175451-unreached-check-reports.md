type: Changed

**A program holds the code that reports a failed check only when a check can call it**: an index under `#no_bounds_check`, and a check in a procedure with no context (`"contextless"`, `"c"`, `"win64"`), no longer bring `bounds_failed`, `trap_failed` and their helpers of the prelude, about 2 KB, into the program. Such a check traps with no report, as before.
