type: Added

**Native Windows self-hosted compiler driver**: `formula.exe` now runs natively on Windows x86-64 using Win32 `kernel32.dll` calls for file I/O, directory traversal, process execution, path normalization, and virtual memory. The driver defaults to `--target windows` on Windows, emits standalone PE32+ executables with full DLL imports, and wires `--emit-obj` to COFF `.obj` emission.
