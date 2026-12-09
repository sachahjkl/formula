type: Fixed

**An element of a constant that names another constant keeps its value**: `[2]Color{PINK, THEME.accent.foreground}`, an element of another constant table, a field of a literal, a conversion, a ternary or a `#run` in a constant aggregate was zero in each mode, with no error; each now has its value, also in `#assert`, an array length and a variable of the file. A constant whose value reads a variable or calls a procedure without `#run` is now an error, and `g := TABLE[1]` gives `g` the type of the element, not `int`.
