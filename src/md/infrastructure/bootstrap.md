# The bootstrap of the compiler

## Purpose

The compiler is the native compiler of the bootstrap of modus: the chain hex0, stage0, M2-Planet, Mes, chibicc, then this compiler, then modus (`src/md/features/bootstrap.md` of modus). This file says in what the compiler is written and why it stays so.

## The decision: C first, then formula built by the C compiler

The owner decided on 2026-12-01: the compiler is written in C first, and rewritten in formula once the C compiler is a stable base.

- **The C compiler is the stage of the bootstrap.** chibicc builds it in the native chain of modus, and it builds the compiler written in formula. The chain is then: chibicc, the C compiler of formula, the formula compiler of formula, modus.
- **The rewrite waits for a clean bootstrap path**: the C compiler compiles all of modus and its machine tests pass, the compiler is an input of a lexicon of modus (`lexicon.lex`, `pins.lex`, an output of `lexpkgs`), and the native chain runs it on modus.
- **The cost:** the C compiler stays able to compile the formula compiler: the subset of the language that the formula compiler uses is a part of the tests of the C compiler. A fixed point is added: the formula compiler built by the C compiler builds itself to the same bytes.
- **Why first in C.** The language grows while its first users come: a compiler in its own language moves with each change of the language. The C compiler also keeps the chain short until the rewrite.

## Frozen debug-only Stage 0 C seed (Bootstrap Phase 1)

`bootstrap/` is frozen as a debug-only Stage 0 C11 seed whose single responsibility is compiling `src/build.fm` into `stage1` (byte-identical under `clang` and `chibicc`). The optimizer, vectorizer, SLP, inliner, docs generator, test runner, and IR printer (`optimize.c`, `vectorize.c`, `slp.c`, `inline.c`, `docs.c`, `test.c`, `ir_print.c`) were deleted from `bootstrap/`. All tests (`tests/*.fm`, `tests/language/*.fm`, examples, EFI, Modus, Raylib), `--release` optimization, documentation, site generation, benchmarks, fuzzing, and release packages (`formula_fm package`, `flake.nix`, GitHub Releases) run exclusively on the pure-Formula self-hosted compiler (`build/selfhost/stage3_release[.exe]`).

## The C of the compiler

- **C11 that chibicc accepts.** No inline assembly, no intrinsics of the processor (no `immintrin.h`), no vector types of a compiler, no `_Complex`, no `long double`, no extension of GNU that chibicc does not parse.
- **No header of a C library**, not even those of chibicc: `base.h` declares the integer types, `bool` and the copies of memory, and `memory.c` gives `memcpy` and its neighbours. clang builds with `-nostdinc -ffreestanding` on Linux, so the two Linux builds read the same declarations. Memory, files, threads and the clock of the measures come from one system file for each platform: `system_linux.c` (Linux syscalls), `system_windows.c` (Win32 kernel32/synchronization imports declared directly without `<windows.h>`), and later `system_modus.c` (the calls of modus). Similarly, the in-memory test runner has `runner_linux.c` and `runner_windows.c` (with a Win64-to-System-V trampoline preserving Win64 callee-saved registers including `rdi`, `rsi`, `r15`, and `xmm6`–`xmm15`).
- **No variadic procedure**: the `va_list` of chibicc and of clang differ, and the compiler prints with one procedure for each kind of value.
- **The system call and the entry are assembly** (`system_linux.s`): chibicc has no inline assembly.
- **Atomics**: the compare-and-swap and the exchange that chibicc gives, behind `atomic.h`.
- **A struct of more than 16 bytes as a return value was a fault of chibicc**, found on 2026-12-01 in `loads_forward`: the callee returned in `rax` the address of its own copy, in its dead frame, instead of the buffer of the caller, and a caller that moved `rsp` first (`f(make(), local)`) lost the bytes past the first 16. The two builds of formula then differed. modus fixed it in chibicc (`0010-result-of-a-large-struct.patch`, with a fourth kind of call in its ABI matrix that finds it), and the pin of modus has that patch, so the form is allowed again.
- **Speed without SIMD.** The lexer uses operations of 64-bit integers ([compiler_architecture.md](compiler_architecture.md), "The lexer and the parser").
- **One translation unit.** `bootstrap/formula.c` includes each C file of `bootstrap/` (not the files of another system, `*_modus.c`), and each compiler of C compiles that one file: no list of objects to link but the assembly of Linux, and clang `-O2` inlines across the files. The project tool refuses a C file of `bootstrap/` that `formula.c` does not include. Measured on 2026-12-02: the compiler built by clang `-O2` checks and generates the corpus in 545 ms on one thread against 598 ms with one object for each file; the full release build takes 15 s against 27 s, and the debug build 2.9 s against 3.2 s. A static name is then unique in the whole compiler: a file names its helpers by its subject (`x64_emit`, `lower_target_push`).
- **Two builds in the checks**: clang (the fast compiler of the host) and chibicc (the compiler of the chain). Both compile `bootstrap/formula.c` with zero warnings and must produce byte-identical `stage1` binaries from `src/build.fm`.
- **Opt-in Linux sanitizer build (`-DFORMULA_SANITIZE`)**: `./build/formula_fm sanitize` compiles `bootstrap/formula.c` with `BENCHMARK_CC` (`-fsanitize=address,undefined -fno-sanitize-recover=all`), linking libc and pthreads through `bootstrap/system_sanitize_linux.c` instead of `bootstrap/system_linux.s`. The shim bridges thread creation (`pthread_create`), thread-local storage (`_Thread_local` in place of raw `fs:0`), `runner_call`, and `system_call`, while `bootstrap/arena.c` poisons reset and `temp_end` arena ranges with ASan. Neither clang freestanding nor chibicc sees `bootstrap/system_sanitize_linux.c`. `sanitize` exercises Stage 0 C's sole job (`build --out <dir> src/build.fm`) across default, 16-thread, and chunked schedules.

## The pin of modus

- **chibicc comes from modus.** The flake reads the commit of modus from `pins.lex` and builds `src/outside/chibicc/chibicc_host.nix` of modus through `callPackage`: the upstream driver with the patches that modus chooses for a compiler of the host. formula holds no copy and no list of the patches of chibicc.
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
