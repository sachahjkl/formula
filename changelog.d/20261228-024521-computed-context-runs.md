type: Fixed

**Computed array runs keep per-element selection inside operands and expansions.** A deferred `#run` now selects and rewrites its signature for each reached element, restores all operand annotations across suspended retries, and keeps pending dependencies as waits in both `Add` and `Modify` workspaces.
