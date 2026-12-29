type: Fixed

**Inferred literals in operator calls.** An indexed write such as `table[2] = {number}` takes the literal's type from the selected setter without crashing the compiler.
