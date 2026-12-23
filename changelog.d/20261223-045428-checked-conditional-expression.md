type: Fixed

**Compile-time conditional expressions**: Expressions that use `#if` now compile when the condition compares an imported target constant, such as `target.OS == .Windows`.
