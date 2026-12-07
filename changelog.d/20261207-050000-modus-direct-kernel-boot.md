type: Added

**Direct Modus kernel and UEFI bootloader verification in `formula_fm modus_tests`.** Automatically compiles the pinned native Modus kernel (`build/modus/modulus`) to Modus v9 `.module` and 0-SIMD ELF64 `.o` plus the UEFI bootloader (`build/modus/boot`) embedding the compiled kernel `.module`, verifying debug and `--release` determinism across 1 and 4 threads.
