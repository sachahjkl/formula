type: Fixed

**Constant dependencies in `#run`**: A chain of direct calls can read forward constants without losing values or compile-time effects. If nested execution reaches its limit, the compiler reports the failing `#run`.
