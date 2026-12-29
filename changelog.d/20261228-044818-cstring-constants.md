type: Fixed

**Constant C string conversions preserve addresses.** Imported C string constants now compile.
Converting a literal through a string view keeps its address even if a zero byte shortens the view.
A null string converts back to a null C string.
