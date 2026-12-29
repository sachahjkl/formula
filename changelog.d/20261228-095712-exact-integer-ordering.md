type: Fixed

**Exact integer ordering**: `min`, `max`, `clamp` and `abs` preserve both words of untyped integers. An inferred `int` reports a range error if the result does not fit.
