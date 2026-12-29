type: Fixed

**Closure capture checks in slice loops**: The compiler recognizes exact slice lengths in `for` and zip loops. It also checks the final subview of a loop without adding positions from later iterations.
