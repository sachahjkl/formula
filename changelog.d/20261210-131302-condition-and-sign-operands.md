type: Fixed

**A condition takes a boolean, and a sign takes a number**: the condition of `if`, `for`, `a if c else b`, `#if` and `#assert` and each operand of `&&` and `||` give an error that names the type of a non-boolean, and `-` and `+` one for an operand that is not a number (`~` for one that is not an integer, a boolean or a set), in a body and in a constant; before, a number or a pointer was a true condition when not zero, and a string, a record or `-true` passed the check, then stopped the build with an internal error or left a constant with no value.
