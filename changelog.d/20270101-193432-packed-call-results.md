type: Fixed

**C calls return records safely into packed fields.** Direct calls and calls through a procedure value now pass an aligned result address on Darwin ARM64, SysV AMD64 and Win64.
