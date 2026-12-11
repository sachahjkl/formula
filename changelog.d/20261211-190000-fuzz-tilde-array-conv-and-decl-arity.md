type: Fixed

**Check `~` on untyped constants as a whole expression, lower scalar-to-array conversions, and reject extra values in single-variable declarations.** `~CONSTANT` expressions targeting unsigned integers now range-check the folded result rather than the inner operand (e.g. `~(~455)` into `u16`), explicit scalar-to-fixed-array conversions (`[64]i8(v)`) now lower cleanly, and single-name variable declarations with extra values (`mixed := a, b`) now report a checker error.
