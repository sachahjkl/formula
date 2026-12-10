type: Fixed

**A declaration whose value fails gives one error**: its names still exist, so each later use no longer gives a second error, `undeclared identifier`, for the forms `a := value`, `a, b := x, y`, `a, b := call()` and `a, b: Type`.
