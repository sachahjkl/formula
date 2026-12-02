type: Changed

**Modus `boot.efi` builds and boots the full Modus OS from Formula**: `compiler.procedure_place` now resolves external no-body declarations in imported modules, `examples/modus_boot/build.fm` binds `erase_secret_bytes` and `erase_stack_below_the_caller` alongside `boot_jump`, and `formula:pe`, `formula:elf`, and `formula:elf_wrapper` copy image sections with `copy` instead of byte loops. Formula builds the real 76 MB `boot.efi` of Modus in 0.75 s (debug) and 1.05 s (release), byte-identical between clang and chibicc, and boots Modus end-to-end in QEMU/OVMF.
