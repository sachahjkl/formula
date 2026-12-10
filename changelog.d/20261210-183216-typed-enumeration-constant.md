type: Fixed

**A typed constant whose value is `.Member` has its value**: `BLUE : Color : .Blue` gave `the constant BLUE has no value` at its first use in a constant, and stopped the build of a procedure that converted it (`int(BLUE)`) with an internal error.
