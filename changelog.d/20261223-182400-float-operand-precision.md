type: Fixed

**Constant arithmetic with `f32` operands**: the compiler now rounds each operation and converts both operands before a comparison. An ordinary conditional keeps the precision of its common branch type. Untyped expressions still round once at conversion.
