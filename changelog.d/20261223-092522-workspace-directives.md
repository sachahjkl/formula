type: Fixed

**Workspace directives can wait for added code.** File-level `#if` and `#insert` deliver ready declarations once, even in additions with no other declarations. If a name remains unknown when additions stop, the workspace reports an error.
