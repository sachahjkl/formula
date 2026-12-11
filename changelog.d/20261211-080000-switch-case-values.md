type: Fixed

**A case of a switch has the type of its subject**: `case "x"` of a switch on an `int` is an error that names both types, and a switch with no subject takes only conditions, so `case LIMIT` of an integer and `case _` are errors, where the compiler stopped with an internal error or took a number as a condition.
