type: Changed

**`pe.file_object` writes the thread-local variables, CodeView lines, `.bss` and the full start of a Windows program**: with an entry, the object holds `main`, `WinMain` and `__formula_crt_startup` with its `.drectve`, where it held a `main` of 25 bytes, and the entry that a build program names keeps its symbol unless it is named `main`, in `elf.file_object` too. The new `pe.object_file` writes the object of an `image.Image`.
