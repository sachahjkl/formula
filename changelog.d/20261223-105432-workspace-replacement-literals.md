type: Fixed

**Procedure literals in replacement bodies**: When a `#run` waits for added code, the workspace now checks later procedure literals again with their enclosing scope. A valid `return` no longer causes error E5160.
