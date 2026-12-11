type: Fixed

**`min`, `max`, `clamp` and `abs` check their arguments**: they compare numbers, enumerations or pointers of one type, so `min(9.75, "/etc/hosts", 2.5)`, `min(text, other)`, `max(count, ratio)` of an `int` and an `f64` and `abs(flag)` are errors, where the compiler stopped with an internal error or dropped a fraction; a constant with such a value is an error at its value, not at each use.
