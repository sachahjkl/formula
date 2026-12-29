type: Fixed

**Run inputs in compilation probes**: `compiles` rejects local constant initializers whose `#run` reads an enclosing runtime local. This check also applies to the element of an empty computed array.
