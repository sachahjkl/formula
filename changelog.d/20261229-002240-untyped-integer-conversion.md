type: Fixed

**Untyped saturation and rotation check dynamic operands.** If the operation defaults to `int`, an out-of-range value now traps at the operator, including in `#run`. Rotation distances keep their full range.
