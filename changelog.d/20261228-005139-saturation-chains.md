type: Fixed

**Long chains of saturating operators compile faster.** When no integer type sets the width, the checker reuses earlier sums in expressions that alternate `+` and `+|`.
