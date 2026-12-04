type: Added

**Windows x86-64 COFF `.obj` emission (`formula:pe`)**: Added `pe.file_object` and `pe.write_object` to emit deterministic Microsoft PE/COFF x86-64 relocatable object files with `.text`/`.rdata`/`.data` sections, `IMAGE_REL_AMD64_ADDR64` and `IMAGE_REL_AMD64_REL32` relocations, COFF symbol and long-name string tables, and optional Win64 entry wrappers verified with `llvm-objdump` and `lld-link`.
