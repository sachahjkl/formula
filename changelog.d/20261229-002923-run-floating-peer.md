type: Fixed

**Use the floating operand on either side of `#run`.** Both `(#run(1 / 2)) + 0.0` and `0.0 + (#run(1 / 2))` now give `0.5`. Both orders reject integer saturation in a floating calculation.
