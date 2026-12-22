type: Fixed

**Evaluate an explicit conversion after its operand.** `f32(1 / 2)` now gives zero in constants and at runtime. Use `f32(1.0 / 2)` for a fraction.
