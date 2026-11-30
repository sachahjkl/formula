# The speed budget

## Purpose

This file gives the plan values of the time of each phase, so that each layer of the compiler is measured against a number. A plan value is replaced by a measure when the code of its phase exists.

## The machine

The development machine: Intel Xeon E-2388G, 8 cores and 16 threads, 3.2 GHz base, up to 5.1 GHz on one core, AVX-512. The plan takes 4.5 GHz on all cores, and 9 effective cores for 16 threads (8 cores and a gain of the second thread of each core of about 12%; to measure).

## The targets

- **Goal: 1,000,000 lines per second**, wall time, from the reading of the sources to the written outputs, with debug information and the optimisations of [compiler_architecture.md](compiler_architecture.md). All of modus (about 1.09 million lines) in about 1.1 s.
- **Floor: 300,000 lines per second.** All of modus in about 3.6 s. The release of the compiler needs the floor.
- **The code: at most 1.5 times the time of LLVM** on each measure run of `modustool screenshots`, and no missed frame budget (the bound of the bootstrap of modus).

A line is a line of the source that is not empty and not only a comment. The measure gives both counts.

## The budget per line

At the goal, 9 effective cores and a serial part of 5% give 0.95 s × 9 cores for 1,000,000 lines: 8.5 µs, so about 38,000 cycles, of the time of one core for each line. The plan uses about 60% of it, so that the serial part and an uneven split of the work have margin:

| Phase | Cycles per line | Note |
|---|---|---|
| Read and lex | 150 | About 5 cycles for each byte; a line has about 30 bytes |
| Parse | 400 | About 6 tokens and 4 nodes for each line |
| Collect and typecheck | 3,000 | Includes the interning of names and types, and the instances |
| `#run` and the build program | 1,000 | An average: zero for most packages |
| Lower to SSA | 1,500 | |
| Optimisations | 6,200 | The sum of the table of [compiler_architecture.md](compiler_architecture.md), "The optimisations" |
| Instruction selection | 2,500 | |
| Register allocation | 4,000 | |
| Encode | 800 | |
| Debug facts | 800 | Lines, types and variables |
| Place and write | 300 | Serial for each output, parallel between outputs |
| **Total** | **20,650** | About 220,000 lines per second on one core |

At the floor, 300,000 lines per second asks 1.4 cores at that rate: the floor holds with a parallel speedup of 2 and with each phase two times over its plan.

## The measures

- **`lines per second`** of a whole build of a corpus, and the time of each phase from the message `Complete`. The corpora: a generated corpus of 1,000,000 lines with the mix of declarations of modus; the translated `src` of modus when it exists.
- **The time of each phase on one thread**, so a loss of the parallel split does not hide a slow phase.
- **The parallel speedup**: the time on 1 thread divided by the time on 16 threads.
- **The code**: the measure runs of `modustool screenshots` on the image built by formula and on the image built by LLVM, the same day on the same machine.
- **The memory**: the peak of committed memory of a build of modus. Plan value: under 4 GiB.

## The rules

- **Measure, do not guess.** Each figure of this file is a plan value until its phase exists. The first measure of a phase replaces its row, with the date and the corpus.
- **Measure with an optimised build** of the compiler (`-O2` of clang, and the build of chibicc, separately). Iterate with a fast build of the compiler.
- **A loss is read to its cause.** A phase that goes past two times its row is a fault of design to read before new work on that phase.

## Where the risk is

- **The optimisations and the allocator** are 50% of the budget, and the speed of the code depends on them. If the code is past 1.5 times LLVM, the passes grow; their cost per line is then measured against the remaining margin.
- **chibicc** keeps each value on the stack. A compiler built by chibicc runs several times slower than the one built by clang. That build serves the chain of the bootstrap only; its speed is a measure, not a target.
