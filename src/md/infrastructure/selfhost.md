# Self-hosting compiler (`selfhost/`)

## Purpose

`selfhost/` is a complete, modular Formula compiler written in Formula itself using the `formula:*` standard library (`formula:memory`, `formula:hash`, `formula:strings`). It compiles multi-module Formula programs directly into standalone static x86-64 Linux ELF64 executables with zero C library and zero external linker, and compiles its own entire source tree to a cryptographic byte-for-byte fixed point (`BLAKE3(stage2) == BLAKE3(stage3)`).

## Pipeline and module layout

1. **`selfhost/lexer/`** — Tokenizer with source byte spans, line/column lookup, all Formula keywords (`union`, `bit_set`, `distinct`, `in`, `not_in`), decimal/hex/binary/octal integer literals and decimal/scientific floating-point literals with `_` separators, string and character escapes, and line + nested block comments.
2. **`selfhost/parser/`** — Data-oriented recursive-descent + precedence-climbing parser storing flat AST node arrays in explicit arenas: modules, imports, `#collection`, structs (including polymorphic `struct($A, $B: typeid)`), enums, tagged unions, `bit_set`, `distinct` types, constants, globals, procedures (with polymorphic `$T` parameters, multiple returns, and optional calling convention), statements (`if`/`else`, `for` infinite/condition/3-clause/range/slice, `switch`, `switch [\&]v in u`, `defer`, `return`, `break`, `continue`, `#assert`), and expressions (short-circuit `&&`/`||`, `in`/`not_in`, `u.(T)` type assertions, compound literals, slicing, casts, `transmute`, dot-enum shorthand, ternary `a if c else b`, builtins).
3. **`selfhost/checker/`** — Multi-module loader (relative paths, `#collection`, `--collection`, `formula:*`, `base:intrinsics`), deterministic directory traversal (`getdents64` sorted by raw UTF-8 bytes), symbol tables, x86-64 ABI layout (sizes, alignments, struct field offsets, union tag offsets, `bit_set` backing widths), strict `distinct` assignability checks, on-demand polymorphic struct and procedure monomorphization with deterministic caching and a nesting depth limit of 32, constant folding, and `file:line:col` diagnostics.
4. **`selfhost/codegen/`** — Deterministic x86-64 code generator (`codegen.fm`, `encoder.fm`, `optimize.fm`) and standalone ELF64 emitter (base `0x400000`, `_start` passing Linux `argc`/`argv` to `main`, `.text` RX, `.rodata` R, `.data` RW, ELF64 `.symtab`/`.strtab`/`.shstrtab`). Supports scalar SSE2 `f32`/`f64` arithmetic, NaN-safe `ucomiss`/`ucomisd` comparisons, signed/unsigned integer-float conversions, tagged union packing/dispatch/type assertions, `bit_set` operations and `card`, direct `syscall`, `mem_zero`, `mem_copy`, and an O(1)-memoized local optimizer (integer/float constant folding, algebraic identities, power-of-two shift reductions, and dead-branch elimination for constant `if`/ternary/logical conditions).
5. **`selfhost/driver/`** — CLI (`build`, `check`, `version`, `--help`, `--collection`, `-o`), Linux syscall I/O, and semantic terminal formatting.
6. **`selfhost/build.fm`** — Stage 0 build program used by the C `formula` compiler (`formula build --out build/selfhost selfhost/build.fm`) to produce `build/selfhost/stage1`.

## Bootstrap verification (three-stage fixed point)

1. **Stage 0 -> Stage 1**: The C compiler (`build/clang/formula` and `build/chibicc/formula`) compiles `selfhost/` into `build/selfhost/stage1`.
2. **Stage 1 -> Stage 2**: `stage1` compiles the entire `selfhost/` source tree into `build/selfhost/stage2`.
3. **Stage 2 -> Stage 3**: `stage2` compiles the entire `selfhost/` source tree into `build/selfhost/stage3`.
4. **Fixed point**: `stage2` and `stage3` MUST be identical byte for byte (`SHA256(stage2) == SHA256(stage3)`).
5. **Functional battery**: `stage2` compiles and executes 8 positive test programs (arithmetic, core features, stdlib BLAKE3, multi-module imports, `f32`/`f64` SSE2 floats, tagged unions/`bit_set`/`distinct`, polymorphic procs and structs, and local optimization) and rejects 7 invalid programs (undeclared identifier, failed `#assert`, call arity, `distinct` mismatch, invalid union variant, recursive polymorphic struct, and recursive polymorphic procedure) with non-zero exit status and diagnostics.

## Growth path toward full `src/*.c` parity

The C compiler (`src/*.c`) remains the bootstrap stage compiled by chibicc for Modus (`bootstrap.md`). `selfhost/` now covers monomorphic and polymorphic procedures and structs, `f32`/`f64` SSE2 floats, tagged unions with `switch v in u` and `u.(T)`, `bit_set`, `distinct` type checking, local optimization, module imports, multi-returns, `defer`, slices, fixed arrays, structs, enums, `transmute`, and direct Linux syscalls. Remaining items toward full `src/*.c` parity: SIMD/vectors, `#run`/`#insert` metaprogramming, PE32+ output, and SSA register allocation.
