type: Changed

**`std:threads`, `std:net/socket` and the console output of `std:format` follow the target alone, as `std:os` does**: an `--impure` build for a Linux target on a Windows host now runs their Linux code, not Win32 calls, and an `--impure` build for a freestanding or Modus target on a Linux host gets the failure stubs of `std:threads`, not Linux threads. The program that a build writes no longer depends on the system that runs the compiler.
