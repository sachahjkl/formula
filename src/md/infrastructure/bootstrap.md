# The bootstrap of the compiler

## Purpose

The compiler is the native compiler of the bootstrap of modus: the chain hex0, stage0, M2-Planet, Mes, chibicc, then this compiler, then modus (`src/md/features/bootstrap.md` of modus). This file says in what the compiler is written and why it stays so.

## The decision: C that chibicc compiles, with no self-hosting

The compiler is written in C, and stays in C.

- **The chain stays short.** chibicc compiles the compiler, and the compiler compiles modus. A compiler written in formula needs a formula compiler before it: a second compiler in C to start, or a binary seed. Either one is a step that the chain of modus must prove.
- **Self-hosting adds a fixed point** (formula builds formula to the same bytes) and the work to keep a C seed equal in meaning to the compiler in formula.
- **The cost:** the compiler does not use the context, `#run` or the build messages of its own language. The compiler is about 50,000 lines (the estimate of the bootstrap of modus: a front end of 30,000 to 40,000 lines and a backend of 15,000 to 20,000), which C keeps clear with arenas and flat arrays.
- **The measure that opens the question again:** the compiler passes 100,000 lines of C, or a part of it written in formula measures half or less of its C.

## The C of the compiler

- **C11 that chibicc accepts.** No inline assembly, no intrinsics of the processor (no `immintrin.h`), no vector types of a compiler, no `_Complex`, no `long double`, no extension of GNU that chibicc does not parse.
- **No header of a C library**, not even those of chibicc: `base.h` declares the integer types, `bool` and the copies of memory, and `memory.c` gives `memcpy` and its neighbours. clang builds with `-nostdinc -ffreestanding`, so the two builds read the same declarations. Memory, files, threads and the clock of the measures come from one system file for each platform: `system_linux.c` (system calls of Linux) and later `system_modus.c` (the calls of modus).
- **No variadic procedure**: the `va_list` of chibicc and of clang differ, and the compiler prints with one procedure for each kind of value.
- **The system call and the entry are assembly** (`system_linux.s`): chibicc has no inline assembly.
- **Atomics**: the compare-and-swap and the exchange that chibicc gives, behind `atomic.h`.
- **Speed without SIMD.** The lexer uses operations of 64-bit integers ([compiler_architecture.md](compiler_architecture.md), "The lexer and the parser").
- **Two builds in the checks**: clang `-O2` (the fast compiler of the host) and chibicc (the compiler of the chain). Both must give the same bytes for each output of the test corpus.

## The checks of the chain

- **Diverse double compilation.** The compiler built by clang and the compiler built by the chibicc of the chain build the whole image of modus. The two images are the same bytes.
- **The compiler as a module of modus.** On modus, the compiler is one module that a recipe runs, with its inputs lent as memory and its outputs written to lent memory. It reads no path.

## Refused forms

- **Self-hosting.** Section "The decision".
- **C++.** chibicc does not compile it, and the chain of modus refuses C++ (option A of the bootstrap of modus).
- **A C compiler of the host only** (features of clang or gcc). The compiler must be a stage of the native chain.
