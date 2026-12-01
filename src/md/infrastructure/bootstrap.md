# The bootstrap of the compiler

## Purpose

The compiler is the native compiler of the bootstrap of modus: the chain hex0, stage0, M2-Planet, Mes, chibicc, then this compiler, then modus (`src/md/features/bootstrap.md` of modus). This file says in what the compiler is written and why it stays so.

## The decision: C first, then formula built by the C compiler

The owner decided on 2026-12-01: the compiler is written in C first, and rewritten in formula once the C compiler is a stable base.

- **The C compiler is the stage of the bootstrap.** chibicc builds it in the native chain of modus, and it builds the compiler written in formula. The chain is then: chibicc, the C compiler of formula, the formula compiler of formula, modus.
- **The rewrite waits for a clean bootstrap path**: the C compiler compiles all of modus and its machine tests pass, the compiler is an input of a lexicon of modus (`lexicon.lex`, `pins.lex`, an output of `lexpkgs`), and the native chain runs it on modus.
- **The cost:** the C compiler stays able to compile the formula compiler: the subset of the language that the formula compiler uses is a part of the tests of the C compiler. A fixed point is added: the formula compiler built by the C compiler builds itself to the same bytes.
- **Why first in C.** The language grows while its first users come: a compiler in its own language moves with each change of the language. The C compiler also keeps the chain short until the rewrite.

## The C of the compiler

- **C11 that chibicc accepts.** No inline assembly, no intrinsics of the processor (no `immintrin.h`), no vector types of a compiler, no `_Complex`, no `long double`, no extension of GNU that chibicc does not parse.
- **No header of a C library**, not even those of chibicc: `base.h` declares the integer types, `bool` and the copies of memory, and `memory.c` gives `memcpy` and its neighbours. clang builds with `-nostdinc -ffreestanding`, so the two builds read the same declarations. Memory, files, threads and the clock of the measures come from one system file for each platform: `system_linux.c` (system calls of Linux) and later `system_modus.c` (the calls of modus).
- **No variadic procedure**: the `va_list` of chibicc and of clang differ, and the compiler prints with one procedure for each kind of value.
- **The system call and the entry are assembly** (`system_linux.s`): chibicc has no inline assembly.
- **Atomics**: the compare-and-swap and the exchange that chibicc gives, behind `atomic.h`.
- **No small record by value in a call with many arguments.** The chibicc build passed a record of two `u32` wrongly as an argument before two pointers, and the callee wrote through a broken pointer (2026-12-02, the halves of the integers of 128 bits). Such helpers take and give records through pointers. `formula test` finds a fault of this kind when a test file reaches the code.
- **Speed without SIMD.** The lexer uses operations of 64-bit integers ([compiler_architecture.md](compiler_architecture.md), "The lexer and the parser").
- **Two builds in the checks**: clang `-O2` (the fast compiler of the host) and chibicc (the compiler of the chain). Both must give the same bytes for each output of the test corpus.

## The pin of modus

- **chibicc comes from modus.** The flake reads the commit of modus from `pins.lex` and builds the upstream source that `src/outside/chibicc/chibicc.nix` of modus names, with the patches of modus that keep the output of upstream: GNU assembly for a program of Linux (0002, 0006, 0007, 0008, 0009). The others make the assembly and the units of the module of modus, and 0004 needs a system file of that module. formula holds no copy of the patches of chibicc.
- **modus is pinned as modus pins its inputs**, not as a flake input: `catalog.github.source(repository = "sachahjkl/modus", branch = "master")` in the `lexicon.lex` of formula, and its commit, Nix archive hash and tree in `pins.lex`, written by `modustool pins update`.
- **The reader of the pins is a copy of `tools/modustool/pins/pins_reader.nix` of modus**, in `nix/pins_reader.nix`, as tack writes its resolver into each repository that it manages. Nobody edits the copy by hand. A check of the flake refuses it when it differs, byte for byte, from the reader in the pinned modus tree. A change of the pin of modus and the copy of its reader go in one commit.
- **Refused: a second pin of modus or of its reader** (a hash in `flake.nix`, or a repository of its own for the reader). Two pins of one thing can disagree.

## The checks of the chain

- **Diverse double compilation.** The compiler built by clang and the compiler built by the chibicc of the chain build the whole image of modus. The two images are the same bytes.
- **The compiler as a module of modus.** On modus, the compiler is one module that a recipe runs, with its inputs lent as memory and its outputs written to lent memory. It reads no path.

## Refused forms

- **Self-hosting from the start.** The language changes with each layer; a compiler in formula needs a compiler of formula before it, so the C stage is needed anyway.
- **C++.** chibicc does not compile it, and the chain of modus refuses C++ (option A of the bootstrap of modus).
- **A C compiler of the host only** (features of clang or gcc). The compiler must be a stage of the native chain.
