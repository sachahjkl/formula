type: Fixed

**`#run` context assertion handler and fault diagnostics on the IR.** Failed assertions, panics, bounds checks, and traps during `#run` now call `context.assertion_failed` when set, matching native execution. When a fault stops `#run`, the error points to the exact failing expression with its subject-named message and a note naming the `#run` site.
