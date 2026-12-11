type: Fixed

**Release builds with inlined dead-branch calls**: compiling with `--release` no longer crashes when the inliner expands a procedure that holds a direct call inside an unreachable block.
