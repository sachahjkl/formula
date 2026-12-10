type: Fixed

**A typed constant of the file checks its value against its type**: `C : u8 : 300` held 44 and `C : int : 2.5` held 0 with no error, `C : u8 : "x"` stopped the build with an internal error at its use, and `C : Shape : [2]int{1, 2}` took the type `[2]int`. Each is now an error at the constant, as for a typed constant of a body.
