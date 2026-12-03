type: Added

**Self-hosted compilation of `formula_fm` and freestanding Modus-shaped modules**: `stage2` now compiles `tools/formula_fm` directly into a native Linux x86-64 ELF64 binary with zero C compiler and executes `check` and `modules` cleanly, adding `when` target conditionals, `base:target`/`base:compiler`/`base:runtime` modules, `if` initializers, `offset_of`, local type declarations, `#type` and procedure-type aliases, `rune`, `Atomic(T)` with x86-64 atomic instructions, and `selfhost/tests/modus_module_parity.fm`.
