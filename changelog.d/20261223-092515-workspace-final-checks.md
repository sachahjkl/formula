type: Fixed

**Workspaces check the final program before generation.** After the last edit, workspaces check active file assertions, finish deferred type layouts, execute file `#run` directives and check program identity. A failure returns diagnostics without output.
