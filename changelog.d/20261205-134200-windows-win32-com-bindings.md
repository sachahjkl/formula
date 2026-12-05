type: Added

**Expanded Win32 and COM bindings in `formula:windows`**: `formula:windows` now provides canonical x86-64 Win64 ABI handle types, structures, constants, UTF-16 helpers (`L`, `utf8_to_utf16`, `utf8_to_wstring`, `utf16_to_utf8`, `wstring_to_utf8`), COM shell interfaces (`IFileDialog`, `IFileOpenDialog`, `IFileSaveDialog`, `IShellItem`, `IShellItemArray`, `IFileOperationProgressSink`, `ITaskbarList3`), and DLL bindings across `kernel32`, `user32`, `gdi32`, `dwmapi`, `shcore`, `winmm`, `ole32`, `shell32`, `comctl32`, `comdlg32`, `shlwapi`, `advapi32`, `dbghelp`, `psapi`, and `ntdll`.
