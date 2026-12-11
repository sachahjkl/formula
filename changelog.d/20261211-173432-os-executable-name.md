type: Added

**Executable name helper in `std:os`**: `os.executable_name` returns the base name of the running executable in the caller's allocator, stripping a trailing `.exe` suffix on Windows while preserving dots on Linux.
