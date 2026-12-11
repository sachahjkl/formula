type: Fixed

**The check refuses four forms that stopped the compiler with an internal error**: `transmute` to a type of another size (`transmute(string)0`), `overflow_add` and its neighbours of operands of two types, `&` of the name of a type, and a case of a value whose type does not fit the subject of its `switch` (`case 46` on a union of records). Each is now an error that names its subject.
