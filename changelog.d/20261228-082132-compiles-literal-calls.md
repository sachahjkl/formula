type: Fixed

**Direct calls to procedure literals in `compiles`**: The probe now checks the called body and returns `false` if it is invalid. This includes returning a closure that captures locals.
