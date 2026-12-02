# Self-hosting compiler (`selfhost/`)

## Purpose

`selfhost/` is a complete, modular Formula compiler written in Formula itself using the `formula:*` standard library (`formula:memory`, `formula:hash`, `formula:strings`). It compiles multi-module Formula programs directly into standalone static x86-64 Linux ELF64 executables with zero C library and zero external linker, and compiles its own entire source tree to a cryptographic byte-for-byte fixed point (`BLAKE3(stage2) == BLAKE3(stage3)`).

## Pipeline and module layout

1. **`selfhost/lexer/`** — Tokenizer with source byte spans, line/column lookup, all Formula keywords and operators, decimal/hex/binary/octal integer literals with `_` separators, string and character escapes, and line + nested block comments.
2. **`selfhost/parser/`** — Data-oriented recursive-descent + precedence-climbing parser storing flat AST node arrays in explicit arenas: modules, imports, `#collection`, structs, enums, distinct types, constants, globals, procedures (with multiple returns and optional calling convention), statements (`if`/`else`, `for` infinite/condition/3-clause/range/slice, `switch`, `defer`, `return`, `break`, `continue`, `#assert`), expressions (short-circuit `&&`/`||`, compound literals, slicing, casts, `transmute`, dot-enum shorthand, ternary `a if c else b`, builtins).
3. **`selfhost/checker/`** — Multi-module loader (relative paths, `#collection`, `--collection`, `formula:*`, `base:intrinsics`), deterministic directory traversal (`getdents64` sorted by raw UTF-8 bytes), symbol tables, type layout matching Formula's x86-64 ABI (sizes, alignments, struct field offsets), constant folding, and `file:line:col` diagnostics.
4. **`selfhost/codegen/`** — Deterministic x86-64 code generator and standalone ELF64 emitter (base `0x400000`, `_start` passing Linux `argc`/`argv` to `main`, `.text` RX, `.rodata` R, `.data` RW, ELF64 `.symtab`/`.strtab`/`.shstrtab`, direct `syscall`, `mem_zero`, `mem_copy`, and value-semantic string/slice/struct operations).
5. **`selfhost/driver/`** — CLI (`build`, `check`, `version`, `--help`, `--collection`, `-o`), Linux syscall I/O, and semantic terminal formatting.
6. **`selfhost/build.fm`** — Stage 0 build program used by the C `formula` compiler (`formula build --out build/selfhost selfhost/build.fm`) to produce `build/selfhost/stage1`.

## Bootstrap verification (three-stage fixed point)

1. **Stage 0 -> Stage 1**: The C compiler (`build/clang/formula` and `build/chibicc/formula`) compiles `selfhost/` into `build/selfhost/stage1`.
2. **Stage 1 -> Stage 2**: `stage1` compiles the entire `selfhost/` source tree into `build/selfhost/stage2`.
3. **Stage 2 -> Stage 3**: `stage2` compiles the entire `selfhost/` source tree into `build/selfhost/stage3`.
4. **Fixed point**: `stage2` and `stage3` MUST be identical byte for byte (`BLAKE3(stage2) == BLAKE3(stage3)`).
5. **Functional battery**: `stage2` compiles and runs a suite of positive programs (arithmetic, recursion, structs, pointers, slices, arrays, strings, enums, `switch`, `defer`, multi-module imports, `formula:memory`, `formula:hash`) and rejects invalid programs with non-zero exit status and diagnostics.

## Growth path toward full `src/*.c` parity

The C compiler (`src/*.c`) remains the bootstrap stage compiled by chibicc for Modus (`bootstrap.md`). `selfhost/` begins with the monomorphic core language plus module imports, multi-returns, `defer`, slices, fixed arrays, structs, enums, `transmute`, and direct Linux syscalls, and grows incrementally toward polymorphic monomorphization, unions/bit_sets, `#run`/`#insert` metaprogramming, PE32+ output, and the release optimizer.
