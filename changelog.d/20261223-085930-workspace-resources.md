type: Fixed

**Build programs can load larger projects from disk.** Nested workspaces now use the parent compiler's arena capacity. Projects with more than 2 GiB of resources can pass the same checks as direct builds.
