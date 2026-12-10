type: Fixed

**A Windows program with fibers starts on Windows**: the fiber scheduler imported `WSAPoll` from kernel32.dll, which does not export it, so Windows refused to start a program that `formula build --target windows` wrote with `std:threads/fiber` (exit code 0xC0000139); Wine started it. The scheduler now imports `WSAPoll` from ws2_32.dll.
