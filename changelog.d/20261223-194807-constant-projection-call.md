type: Fixed

**Errors in constant initializers**: When `is_constant` reads an array element or a field, the compiler reports the initializer error once. It still reports errors in the operand and in independent calls. If a valid constant needs a later declaration, the probe can resume without selecting the wrong branch.
