type: Fixed

**Captures in the first local variable.** Returning a borrowed callback after a loop no longer reports a false escape for the first parameter or named result. A closure created in the loop still cannot return a reference to a local variable.
