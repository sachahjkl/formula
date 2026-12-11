type: Fixed

**Each form of an operator checks its operands**: a compound assignment (`point += point`, `flag += flag`, `text += "x"`, `_ &~= 0`), a shift of a float (`1.5 << 2`), an operator on an array of records, strings, booleans or arrays, two arrays of different types, and `1 + "a"` are errors that name the type, where the compiler stopped with an internal error or computed something with no meaning.
