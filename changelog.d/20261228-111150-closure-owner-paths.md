type: Fixed

**Closure diagnostics on independent paths.** The checker reports local captures on valid return paths even when another branch fails type checking. It skips returns that depend on a rejected call.
