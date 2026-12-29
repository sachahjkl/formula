type: Fixed

**WebAssembly shifts.** A 64-bit shift count now keeps all its bits when the shifted value is 32 bits wide. Large counts give the same result as native code and `#run`.
