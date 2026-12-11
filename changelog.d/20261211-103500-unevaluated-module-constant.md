type: Fixed

**Non-constant initializers of typed module constants.** A module constant whose initializer cannot be evaluated at compile time (such as `CONSTANT_0 : uint : (14)(14)`) now reports a clear error during type checking instead of stopping code generation.
