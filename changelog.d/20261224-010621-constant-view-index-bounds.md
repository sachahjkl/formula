type: Fixed

**Bounds checks for constant view reads**: Constant string and slice reads report an out-of-range index at the read, even when nothing uses the result.
