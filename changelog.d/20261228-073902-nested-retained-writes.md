type: Fixed

**Nested compile-time writes**: A caller that reads a `#no_reset` global now preserves changes from a nested `#run` or accepted constraint. Writes to separate fields also survive through aliases.
