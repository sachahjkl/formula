type: Fixed

**Link Linux programs that call system libraries.** On Linux x86-64, `formula build` and `formula run` use the system linker for programs that need foreign procedures. Missing symbols now fail at build time instead of trapping at the first call.
