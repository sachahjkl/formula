type: Fixed

**Bootstrap seed numeric copies and constant floats**: The seed checks that implicit untyped integers fit the target integer type, refuses implicit untyped integers for pointers and bit sets, and refuses finite floats outside `f32` range. An untyped integer expression in a float context keeps its integer value, uses the unsigned conversion path above `i64.max`, converts once for the right rounding, and is refused when its constant evaluator cannot represent it.
