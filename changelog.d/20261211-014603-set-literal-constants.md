type: Fixed

**A set literal with no type in a constant takes the type of the set on the other side of its operator**, as it does in a body: `Y :: X - {.A}` and `S{.A} + {.B}` have their values. Before, for a set of at most 8 bytes, the constant had no value: each use of it was the error "the constant has no value", and `y := Y` dropped the declaration of `y`.
