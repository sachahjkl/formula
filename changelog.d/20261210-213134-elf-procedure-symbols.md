type: Changed

**`elf.procedure_symbols` takes the procedures of an `image.Image`**, where `elf.workspace_symbols` took a workspace. The new `elf.executable_file` writes a static executable from an `image.Image` in memory of an allocator, and `elf.write` calls it.
