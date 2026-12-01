# The benchmarks

## Purpose

The benchmarks find where the optimiser and the backend of formula make code slower than C, Rust and Odin. The goal of the release mode is code at most 1.5 times the time of LLVM ([speed_budget.md](speed_budget.md)); clang, rustc and Odin all use LLVM, so each ratio to C is a distance to that goal. The programs and their rules are in [../../benchmarks/README.md](../../benchmarks/README.md).

## The decisions

- **Whole programs with real algorithms**: a sort, a simulation in floats, a product of matrices, a hash table. Each one stresses a different part: branches and memory, float registers, loads and stores in a loop, multiplication and random access.
- **One algorithm, four idiomatic programs.** A difference of time is then a difference of code generation, not of algorithm. A program in a language uses the normal forms of that language, so the bench does not measure formula against C written as formula.
- **The same result is a condition.** `bench` stops when a language gives another result: a fast wrong program measures nothing.
- **The least time of N runs.** The noise of a host only adds time.
- **Opt-in.** A timing depends on the host and its load, so `bench` is not part of `test` or of `nix flake check`.
- **Two columns for formula.** The executable of the build program, and `formula --release run`. The build program does not pass the release mode to its workspaces today, so its executable has the code of the debug mode. Each column stays: the first measures what a user ships, the second the release code.

## Refused forms

- **Micro-benchmarks of single operations** (one addition in a loop). The optimisers of LLVM remove or vectorise such a loop, and the measure then says nothing about real code.
- **The sorts and hash tables of the standard libraries.** They compare libraries, and formula has none. The program writes the algorithm.
- **A time measured inside the program.** Each language needs its own clock, and formula has no clock yet; the wall time of the process is the same measure for each language.
