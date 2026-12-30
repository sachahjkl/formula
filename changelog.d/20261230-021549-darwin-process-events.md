type: Added

**Process exit events on macOS.** Use `std:sys/darwin` to watch a process with `EVFILT_PROC` and request its wait status with `NOTE_EXITSTATUS`.
