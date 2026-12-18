type: Added

**Compiler build version**: Use `#config(FORMULA_BUILD_VERSION, "unknown")` to embed the executing compiler's version and commit. This works in direct, workspace, and cross builds. A define cannot override the value.
