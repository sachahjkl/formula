type: Fixed

**Short-circuit operators preserve callback bindings.** When the right operand can be skipped, the compiler checks both paths for a returned callback that captures a local variable.
