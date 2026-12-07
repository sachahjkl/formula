type: Fixed

**Set Windows console code page to UTF-8 (`CP_UTF8`) automatically.** Declare `GetConsoleCP`, `SetConsoleCP`, `GetConsoleOutputCP`, and `SetConsoleOutputCP` in `std:sys/windows` and switch the Windows console to UTF-8 on first console check or stdout/stderr write so Unicode glyphs (`◆`, `│`, `✓`, `→`, `└`) render cleanly in PowerShell and cmd.exe.
