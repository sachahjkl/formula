type: Fixed

**Build output with top-level `#run`**: `formula build` writes the requested object, IR, or module even without `main`. `--impure` reports an error when the command cannot run a native build script.
