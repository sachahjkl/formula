type: Added

**First-class inline assembly (`asm(...)`) procedures**: typed `asm(...) -> (...) [ ... ] { ... }` declarations with explicit register and flag bindings (`= %reg`, `-> out = %reg`, `= %flags.<cc>`), `#volatile`, and `#clobber` directives compile directly to x86-64 machine code with automatic callee-saved register preservation, full memory-barrier handling in `--release`, and verbatim preservation in `tools/translate`.
