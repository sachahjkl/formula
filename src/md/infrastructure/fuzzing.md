# Fuzzing

## Purpose

The fuzzer finds crashes, sanitizer errors, optimizer miscompilations, `#run` interpreter divergences, and clang/chibicc determinism violations. Run it with `odin run tools/formula -- fuzz [--count N] [--seed S] [--sanitize]` from the repository root inside `nix develop`.

## Two fuzzers

One command runs two deterministic, seedable fuzzers in order:

1. **Crash fuzzer (lexer, parser, checker, lowering)**: generates adversarial and mutated `.fm` inputs from the seed and compiles each input in debug and `--release` modes (with `--sanitize`, using the ASan+UBSan compiler binary `build/sanitize/formula`).
   - Inputs cover malformed UTF-8, embedded NUL bytes, deep nesting of delimiters and types, degenerate tokens, oversized literals, broken `#run`, `#insert`, `#simd`, `for #simd`, `switch`, polymorphic `where` clauses, struct literals, `transmute`, and random byte/line/token mutations of real `tests/*.fm` files.
   - Each run must exit with code 0 or 1 within a fixed timeout. Exit code 3 (compiler fault), any signal crash, any timeout, or any AddressSanitizer, LeakSanitizer, or UndefinedBehaviorSanitizer report fails the run.
2. **Differential optimizer and backend fuzzer (CSmith-style)**: generates valid, terminating, undefined-behavior-free Formula programs and verifies identical runtime results across four execution paths:
   - `build/clang/formula` debug (`run`)
   - `build/clang/formula --release` (`run`)
   - `#run` compile-time SSA interpreter on the same `entry` procedure
   - `build/chibicc/formula --release` (`run`)
   - On sampled seeds, the fuzzer also compares `build/clang/formula --release code` and `build/chibicc/formula --release code` byte for byte, and runs a parallel schedule determinism gauntlet comparing `--threads 1` against `--threads 16 --chunk-tokens 16 --schedule-seed S` in both debug and `--release` modes. When `--sanitize` is active, it also executes `build/sanitize/formula --release run` and checks for sanitizer reports.
   - Generated programs stress high register pressure (20+ live integers and floats across nested loops and `#force_no_inline` calls), complex control flow (nested `if`/`else`, dense and sparse `switch`, bounded `for` with `break`/`continue`, `defer`, short-circuit `&&`/`||`, ternary), value structs (`<= 16B` and `> 16B` returns), tagged `union`s (`switch v in u` and `switch &v in u`), `bit_set` operations (`+=`, `-=`, `in`, `card`, `.first`, `.last`, iteration), `u128`/`i128` arithmetic, fixed arrays, slices, aliasing pointer stores, bitwise operations, masked shifts, safe signed and unsigned division/remainder, integer/float casts, and `f64` arithmetic.

## Decisions

- **Deterministic seeds.** Every generated input comes from one 64-bit SplitMix64/Xoshiro PRNG keyed by the seed. On failure, the tool prints the exact `--seed S` flag and keeps the failing `.fm` file under `build/fuzz/` for immediate reproduction.
- **Self-contained in `tools/formula`.** No external fuzzer runtime or extra dependency is required.
- **Bounded execution.** Crash runs and differential runs execute under a per-process timeout (`timeout`), and differential loops have static iteration bounds so `#run` and native runs finish in milliseconds.
- **Permanent regressions.** Every compiler bug that the fuzzer finds gets a minimized regression test in `tests/`.

## Refused forms

- **Coverage-guided binary instrumentation (libFuzzer/AFL).** It requires an external runtime and produces non-deterministic corpora across runs. Seeded structured generation plus `tests/*.fm` corpus mutation reaches deep into the checker, optimizer, and backend directly.
- **Unbounded random programs.** A program that divides by zero, indexes out of bounds, or loops forever cannot distinguish a miscompilation from a program fault.
