type: Added

**`--no-simd` flag for kernel compilation**: Add `--no-simd` to `formula` to disable implicit SSE/XMM struct-copy (`movdqu`) and loop/SLP auto-vectorization so kernel builds (such as Modus `src/modulus/`) emit zero floating-point or vector instructions outside explicit save/restore stubs.
