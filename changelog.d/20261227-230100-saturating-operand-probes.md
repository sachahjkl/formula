type: Fixed

**Saturating operands in compile probes.** `compiles` returns false for out-of-range operands in direct and generated expressions. Saturating expressions in `#expand` use the constants from the expansion's scope.
