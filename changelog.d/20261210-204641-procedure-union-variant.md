type: Fixed

**A procedure converts to the variant of its signature in a union**: `Action(seven)` stopped the build with an internal error and `a: Action = seven` was refused by the check, for `Action :: union { proc() -> int, int }`. On Windows each procedure is compiled, so the error showed there even for a procedure that only `#run` calls.
