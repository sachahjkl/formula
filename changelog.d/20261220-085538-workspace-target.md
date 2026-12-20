type: Fixed

**Child compilation targets**: With no explicit system, a workspace now inherits the parent target in both `target.OS` and `#config(TARGET_OS, ...)`. If `Workspace_System` cannot represent the target, `workspace_system` reports E7093.
