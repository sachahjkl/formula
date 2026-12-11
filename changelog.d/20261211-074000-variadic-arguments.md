type: Fixed

**A polymorphic call checks its variadic arguments**: `logged(2, 0, "x", int)` of a `..string` parameter is an error at `int` that names its type and the expected one, where the compiler stopped with an internal error; each wrong variadic argument now names both types.
