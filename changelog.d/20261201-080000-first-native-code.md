type: Added

**The first native code**: `formula run <file> [procedure] [integers]` compiles procedures of integer parameters with `+`, `-` and `*` to x86-64 code and runs them in memory; `formula code <file>` prints the bytes of each procedure, and `formula measure <file>` the time of each phase. On a corpus of 1,000,000 lines, one thread compiles 1,163,781 lines per second from the lexer to the machine code.
