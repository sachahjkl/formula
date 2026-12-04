type: Fixed

**Named return variables assigned before `defer` blocks**: Explicit `return expr` and `or_return` statements now assign named return variables prior to executing `defer` blocks across `bootstrap/lower.c`, `src/codegen/codegen.fm`, and `#run` compile-time evaluation, so `defer if err != .None { ... }` cleanup guards observe the returned value while preserving capture-before-defer return semantics.
