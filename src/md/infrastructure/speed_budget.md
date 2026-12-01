# The speed budget

## Purpose

This file gives the plan values of the time of each phase, so that each layer of the compiler is measured against a number. A plan value is replaced by a measure when the code of its phase exists.

## The machine

The development machine: Intel Xeon E-2388G, 8 cores and 16 threads, 3.2 GHz base, up to 5.1 GHz on one core, AVX-512. The plan takes 4.5 GHz on all cores, and 9 effective cores for 16 threads (8 cores and a gain of the second thread of each core of about 12%; to measure).

## Two modes, two targets

One compiler, one pipeline and one IR give two modes ([compiler_architecture.md](compiler_architecture.md), "The two modes"). Each mode has its own target, because one build cannot reach both: the speed of the compile and the speed of the code pull the budget in opposite directions.

| Mode | What it is for | Goal | Floor |
|---|---|---|---|
| Debug | Each build of a developer, the tests | 1,000,000 lines per second | 300,000 lines per second |
| Release | The image that ships, the measure runs | 300,000 lines per second, code at most 1.5 times the time of LLVM | Code at most 1.5 times the time of LLVM on each measure run, and no missed frame budget |

- **The wall time** goes from the reading of the sources to the written outputs, with debug information.
- **A line** is a line of the source that is not empty and not only a comment. The measure gives both counts.
- **The corpus of the targets** is the `src` of modus, 606,617 lines (2026-11-30): about 0.6 s in debug at the goal, about 2 s in release.
- **Why 1,000,000 lines per second is a debug target.** The figure of Jai is the figure of its own backend, which does not optimise. Optimising compilers run at about 10,000 to 100,000 lines per second on one core: LLVM `-O2` at the low end, the Go compiler at the high end. The release mode of formula aims at the high end of that range, not past it.

## The budget per line

At 1,000,000 lines per second, 9 effective cores and a serial part of 5% give 0.95 s × 9 cores for 1,000,000 lines: 8.5 µs, so about 38,000 cycles, of the time of one core for each line.

| Phase | Debug (cycles per line) | Release (cycles per line) | Note |
|---|---|---|---|
| Read and lex | 150 | 150 | About 5 cycles for each byte; a line has about 30 bytes |
| Parse | 400 | 400 | About 6 tokens and 4 nodes for each line |
| Collect and typecheck | 3,000 | 3,000 | Includes the interning of names and types, and the instances |
| `#run` and the build program | 1,000 | 1,000 | An average: zero for most source modules |
| Lower to SSA | 1,500 | 1,500 | Includes the folding at construction |
| Optimisations | 0 | 25,000 | [compiler_architecture.md](compiler_architecture.md), "The optimisations"; inlining makes more code for each phase after it |
| Instruction selection | 1,500 | 4,000 | Release: on the inlined code |
| Register allocation | 1,500 | 12,000 | Debug: no splitting; release: splitting and hints |
| Encode | 800 | 1,200 | |
| Debug facts | 800 | 1,200 | Lines, types and variables |
| Place and write | 300 | 300 | Serial for each output, parallel between outputs |
| **Total** | **10,950** | **49,750** | |
| **Lines per second on one core** | **about 410,000** | **about 90,000** | |

- **Debug** uses less than a third of the 38,000 cycles: the goal holds with a parallel speedup of 3. The floor holds on one core.
- **Release** at 90,000 lines per second on one core and a speedup of 6 gives about 540,000 lines per second: the goal of 300,000 has a margin of 1.8.

## Measured

**2026-12-01, the first layer** (integers, parameters, `+ - *`, one block for each procedure), one thread, the compiler built by clang `-O2`, the corpus of `odin run tools/formula -- measure`: 1,000,000 lines, 18.6 MB, 5,076,922 tokens, 2,692,307 nodes.

| Phase | Time | Lines per second | ns per line |
|---|---|---|---|
| Lex | 273 ms | 3,665,026 | 273 |
| Parse | 262 ms | 3,811,472 | 262 |
| Check | 203 ms | 4,930,286 | 203 |
| Lower, select, allocate, encode | 121 ms | 8,249,136 | 121 |
| **Lex to code** | **859 ms** | **1,163,781** | **859** |

- **The lexer is 8 times over its plan** (150 cycles, about 33 ns at 4.5 GHz): it reads one byte at a time and writes three arrays for each token. The plan of [compiler_architecture.md](compiler_architecture.md), "The lexer and the parser", is not built yet.
- **The parser is about 3 times over its plan** (400 cycles, about 90 ns).
- The language of this layer is small, so these figures say nothing yet on the typecheck and the backend of the full language.

## The measures

- **`lines per second`** of a whole build of a corpus in each mode, and the time of each phase from the message `Complete`. The corpora: a generated corpus of 1,000,000 lines with the mix of declarations of modus; the translated `src` of modus when it exists.
- **The time of each phase on one thread**, so a loss of the parallel split does not hide a slow phase.
- **The parallel speedup**: the time on 1 thread divided by the time on 16 threads.
- **The code**: the measure runs of `modustool screenshots` on the image built by formula in release and on the image built by LLVM, the same day on the same machine.
- **The memory**: the peak of committed memory of a build of modus. Plan value: under 4 GiB.

## The rules

- **Measure, do not guess.** Each figure of this file is a plan value until its phase exists. The first measure of a phase replaces its row, with the date and the corpus.
- **Measure with an optimised build** of the compiler (`-O2` of clang, and the build of chibicc, separately). Iterate with a fast build of the compiler.
- **A loss is read to its cause.** A phase that goes past two times its row is a fault of design to read before new work on that phase.

## Where the risk is

- **The release optimisations and the allocator** are 75% of the release budget, and the speed of the code depends on them. If the code is past 1.5 times LLVM, the passes grow; their cost is then measured against the margin of 1.8.
- **The growth of inlining** is the largest unknown of the release row: each phase after it works on the inlined code. Its factor is the first measure of the release mode.
- **chibicc** keeps each value on the stack. A compiler built by chibicc runs several times slower than the one built by clang. That build serves the chain of the bootstrap only; its speed is a measure, not a target.
