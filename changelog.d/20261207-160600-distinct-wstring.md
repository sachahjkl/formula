type: Changed

**Make `windows.wstring` a distinct type (`distinct [^]u16`).** Distinguish NUL-terminated UTF-16 pointers (`wstring`, `LPCWSTR`, `LPWSTR`) from raw `[^]u16` buffers at compile time across `std:sys/windows`, `std:os`, `std:threads`, and the compiler driver.
