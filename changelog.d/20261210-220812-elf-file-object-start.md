type: Changed

**`elf.file_object` writes the thread-local variables, the DWARF lines and the full `main` of C**: its `main` calls the entry with `argc` and `argv`, sets `os.args` and `posix.environ` when the program reads them, and returns 0 for an entry with no result, where it passed a slot for the result. The new `elf.object_file` writes the object of an `image.Image`.
