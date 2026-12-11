type: Fixed

**Jump targets in switches, SIMD-vs-scalar comparisons, and mismatched ternary branches.** `continue` and `or_continue` inside a `switch` without an enclosing loop, a labeled `break` or `continue` naming an unknown label or a `switch`, comparing a scalar directly with a `#simd` vector or array, and a ternary `if` expression with incompatible branch types now report clear errors during type checking instead of stopping code generation.
