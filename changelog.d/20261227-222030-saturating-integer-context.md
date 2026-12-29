type: Fixed

**Saturating integer operators.** A typed operand on either side supplies the bounds for `+|`, `-|` and `*|`, including in nested expressions and comparisons. Two untyped operands use the expected integer type, or must fit in `int` without that context.
