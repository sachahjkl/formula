type: Fixed

**A constant of a body takes a type**: `COUNT : u64 : 4` and `M : Maybe(int) : 5` in a procedure are constants of that type, as at the level of the file, where the parser stopped on "expected the end of the statement". The value is checked against the type (`TEXT : u8 : "x"` is an error), and `#run` reads the constant too. `std:lang/parser` gives such a constant as a `Stmt_Const_Decl` with its type in `c`.
