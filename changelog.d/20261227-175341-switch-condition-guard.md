type: Fixed

**Guards on switch conditions**: The compiler reports E5224 for `switch { case condition if guard: ... }`, which ignored the guard. Combine the two conditions with `&&`.
