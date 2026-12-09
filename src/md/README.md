# formula: the intent

This folder holds the intent of formula (<https://srcmd.org>). Read this file first.

## Overview

formula is a language and its compiler. The language is close to base Odin: procedures, records, closed enumerations, unions, distinct types, slices, fixed arrays, bit sets, vectors as first-class types, atomics, volatile access, integers of 128 bits, and type parameters. It adds an implicit context in the form of Jai, compile-time execution of any code, code generation, and a build program that receives the messages of the compiler during the compile.

The primary compiler in `src/` is written in pure Formula, targets x86-64 (Linux ELF64, Windows PE32+, and Modus v9 `.module`), and compiles itself to byte-for-byte fixed points in debug and `--release` modes. A freestanding C11 bootstrap seed in `bootstrap/` (compiled by `chibicc` and `clang`) cold-starts the chain for Modus and Nix without any prior Formula binary.

## The numbers that drive the design

- **Debug mode**: goal 1,000,000 lines per second, floor 300,000, on a Xeon E-2388G with 16 threads ([infrastructure/speed_budget.md](infrastructure/speed_budget.md)).
- **Release mode**: goal 300,000 lines per second, with code at most 1.5 times the time of LLVM on the measure runs of modus.
- **The first user**: the `src` of modus, originally 606,617 lines of Odin converted by the now-retired translator and now 100% native Formula ([infrastructure/translator.md](infrastructure/translator.md), "Retirement").

## The important subtleties

- **The output is the same bytes for the same inputs**, for any count of threads and any schedule. The messages of the build program arrive in waves sorted by the place in the source, never in the order of completion ([features/metaprogramming.md](features/metaprogramming.md), "The phases and the waves").
- **The build program modifies a declaration only in two windows**: before its typecheck, or in the wave of its own `Typechecked` message for a body. Later, a `#run` can have used the old form at one schedule and not at another ([features/metaprogramming.md](features/metaprogramming.md), "The modification mode").
- **A source module builds to a module, which a cache keeps by key.** The key holds the sources, the build program, the compiler, the options and each input that compile-time code read, so a hit is exact ([features/modules.md](features/modules.md)).
- **One workspace builds all of modus.** A source module is typechecked once; a procedure is generated once and placed in each output that reaches it ([infrastructure/compiler_architecture.md](infrastructure/compiler_architecture.md), "One workspace, many outputs").
- **The context costs nothing where it is not used.** It travels in `r15` only in the procedures that need it, computed on the call graph ([features/context.md](features/context.md)). The translated code of modus uses none.
- **Two modes of one pipeline.** Debug aims at the speed of the compile, release at the speed of the code. Both go through the IR, and a procedure that the IR path refuses is an internal error, not a second path ([infrastructure/compiler_architecture.md](infrastructure/compiler_architecture.md), "The two modes").
- **The report of the translator decides the language.** It counts each construct of modus before the first code of the compiler ([infrastructure/translator.md](infrastructure/translator.md)).
- **One writer of the module format.** The compiler in C writes no format: it gives code and facts. The writer of modus, translated to formula and run by the build program, writes the module file. On Linux, an ELF wrapper maps the same module ([infrastructure/outputs.md](infrastructure/outputs.md)).
- **The layout of each type is the layout of Odin**, so the records at the borders of modus keep their bytes after the translation.
- **C11 seed in `bootstrap/`, primary compiler in `src/`.** The `chibicc`-compilable C11 seed (`bootstrap/`) starts the native chain from zero and builds `stage1` of the pure-Formula compiler (`src/`), which then compiles itself to byte-for-byte fixed points (`stage2 == stage3` debug and `stage3_release == stage4_release` release) ([infrastructure/bootstrap.md](infrastructure/bootstrap.md), [infrastructure/selfhost.md](infrastructure/selfhost.md)).

## File Index

- [features/diagnostics.md](features/diagnostics.md): the form of a diagnostic, the line of the source with a caret, and the suggestions of names and fields.
- [features/command_line.md](features/command_line.md): decided, not implemented: each command a procedure of `formula:commands` with a record of options and a reporter of events, the command line derived from those records (scoped flags, help, the closest name, completion), and rich or JSON output
- [features/recordings.md](features/recordings.md): the acceptance spec of the command line and of `std:term`: two recordings, each scene as text with its live frames, how a scene is checked, the corrections of the owner and the open points
- [features/terminal.md](features/terminal.md): steps 1 and 2 implemented: `std:term/style` (colors lowered in OKLab to what the terminal shows, blocks, wrap and cut, the display width from Unicode 17.0.0 tables read at compile time), `std:term/widgets` (spinners, progress, job lines, table, tree, diagnostic frame, diff, box) as pure procedures, `std:term/screen` (a terminal in memory that fails on a sequence it does not know), the capabilities of a terminal, a live region that the workers never wait on with its header on top, the same characters in a pipe, and the showcase; the prompts, raw input and `std:term/app` are left
- [features/language.md](features/language.md): the language: its parts, its fixed semantics, errors, memory, and what it drops from Odin
- [features/match.md](features/match.md): patterns in the cases of `switch`, guards, the `is` test, completeness, the lowering to a chain of tests
- [features/constructs.md](features/constructs.md): decided, not implemented: types and operators over the intrinsics: SIMD loops, volatile pointers, atomics, typed reads, saturating arithmetic.
- [features/data_oriented_constructs.md](features/data_oriented_constructs.md): next-wave data-oriented constructs: `bit_field`, `#place`, caller-scoped `#expand` `defer`, `#no_alias`, zip `for`, `@(cold)`/`#unlikely`, `#threaded switch`, compile-time `#for #fields(T)` with `@Note` queries, `#bake_arguments`, `#modify`, `#rel(i32)` relative pointers, typed-index slices, `#simd[auto]`, `#aosoa[N]T`, and `#pure` + `for #parallel`.
- [features/modules.md](features/modules.md): the source module and the module it builds to, inclusion and imported modules, the pins of outside sources, the cache of modules by key
- [features/context.md](features/context.md): the implicit context: its fields, how it travels in a register, its cost, and the system record of modus
- [features/calling_conventions.md](features/calling_conventions.md): data-driven calling conventions (`Abi_Descriptor` in the backend, future `proc #abi(Descriptor)` with structural type equality for `Preserve_All`, syscalls, interrupts, and VMs)
- [features/notes.md](features/notes.md): typed compile-time `@(...)` notes on declarations, struct fields, enum variants, and parameters for zero-cost `#run`/`#insert` codecs, CLI parsers, UI panels, and live editors
- [features/metaprogramming.md](features/metaprogramming.md): `#run`, `#insert`, the build program, its messages, the waves, the place of generated code, the modification mode, determinism and the interpreter
- [features/visualiser.md](features/visualiser.md): the graphical compilation visualiser driven by `message_next`, `std:media/canvas`, pure-Formula X11 and Win32 hosts, slow mode, and headless verification
- [features/standard_library.md](features/standard_library.md): the layered, data-oriented `std:*` standard library: freestanding core (`memory`, `hash`, `strings`, `collections`, `sort`, `math`, `temporal`, `handles`, `random`, `color`, `bytes`, `output`, `path`, `testing`, `canvas`, `simd`, `utf8`, `io`, `json`, `compress` and single-codec submodules, `media/image` core and format submodules, `command_line`, `crypto` and single-algorithm submodules, `encoding`, `geometry`, `term/style`, `term/widgets`), executable formats, and portable host layer (`os`, `term`)
- [features/upgrade.md](features/upgrade.md): post-quantum Minisign 2 (`SLH-DSA-SHA2-128s`) signing in `std:crypto/minisign2` and `std:crypto/slh_dsa` and the `formula upgrade` / `formula update` self-updater for binary and `library/`
- [features/http_and_fibers.md](features/http_and_fibers.md): stackful fibers (`std:threads/fiber`) with Linux and Windows hardware/software fault isolation, and the hardened fiber-backed HTTP/1.1, TLS 1.3, and WebSocket client and server (`std:net/http`)
- [features/ssh.md](features/ssh.md): clean-room pure-Formula SSHv2 client (`std:net/ssh`) with `curve25519-sha256`, `ssh-ed25519`, `chacha20-poly1305@openssh.com` / `aes128-gcm@openssh.com`, strict KEX, SSH agent, and multiplexed `direct-streamlocal` / `direct-tcpip` / `session` channels
- [infrastructure/compiler_architecture.md](infrastructure/compiler_architecture.md): the pipeline, memory, interning, the IR, the optimisations, the backend and the rules of determinism
- [infrastructure/ir_stack_slots.md](infrastructure/ir_stack_slots.md): two large locals that are never live at the same time share one place in the frame: `Slot_End` at the end of each scope, then a liveness of each slot in the register allocator
- [infrastructure/test_files.md](infrastructure/test_files.md): the directives of a test file (`// run:`, `// trap:`, `// error:`, `// fault:`, `// code:`) and why the runner verifies each one
- [infrastructure/tests_as_code.md](infrastructure/tests_as_code.md): decided, not implemented: tests that are code (`@(test)`, `expect_trap` in a child process, error annotations on their lines, `fault` as an attribute, patterns over `formula ir`), which replace the directives
- [infrastructure/ir_context.md](infrastructure/ir_context.md): `push_context` and `context = value` in the IR: `Context_Set` and its restore at each exit, `Context_Default_Address`, and why no pass moves a read of the context across a change of it
- [infrastructure/ir_expressions.md](infrastructure/ir_expressions.md): the expressions that the lowering writes with existing IR (the equality of aggregates, element-wise operators, `#soa`, slice literals) and the intrinsics with several results
- [infrastructure/ir_vectors.md](infrastructure/ir_vectors.md): `#simd` vectors in the IR: one `Vector_128` for each lane type, native forms where SSE2 has one instruction, lane forms through a slot for the other builtins and the operators, and a vector with no IR type in memory
- [infrastructure/one_ir.md](infrastructure/one_ir.md): steps 1 to 4 implemented: one lowering to the SSA IR, read by debug and release, with no fallback since the AST backend of x86-64 is gone; `#run` and WASM still read the AST (steps 5 and 6); the stage contracts, the plan and the measures of each step
- [infrastructure/backends.md](infrastructure/backends.md): decided, not implemented: a lowering with no machine fact, a legalization and a `Machine` table for each backend, the register allocator as a library of the register machines, one seam for each procedure, `--target <os>-<arch>`, an arm64 stub that keeps the shared stages free of x86, the amd64 scope of `x86_*` intrinsics, and the compiler as the `formula:` collection
- [infrastructure/units.md](infrastructure/units.md): the typecheck by units from the checker of today: the stable numbering of types and procedures, pending tables joined by key, waves, missing names as waits, and the layers
- [infrastructure/state_machines.md](infrastructure/state_machines.md): the tables of transitions of the unit, the workspace, the wave, the windows of modification, a run of the interpreter and the arenas
- [infrastructure/speed_budget.md](infrastructure/speed_budget.md): the machine, the targets of the debug and release modes, the budget of each phase and the measures
- [infrastructure/outputs.md](infrastructure/outputs.md): the compiler writes no format; the writer of modus, the ELF wrapper of a module on Linux, the EFI application of the boot program, the in-memory runner of the tests
- [infrastructure/translator.md](infrastructure/translator.md): historical design and counts of the retired Odin-to-Formula translator for modus, and the native Formula staging transition
- [infrastructure/benchmarks.md](infrastructure/benchmarks.md): the benchmarks against C, Rust and Odin: their purpose, what each program stresses, the method (wall time or user cycles) and the two columns of formula
- [infrastructure/fuzzing.md](infrastructure/fuzzing.md): deterministic crash fuzzing (ASan+UBSan) and differential optimizer/backend fuzzing (`debug == release == #run == chibicc`)
- [infrastructure/bootstrap.md](infrastructure/bootstrap.md): the C11 cold-start bootstrap seed in `bootstrap/`, why chibicc compiles it, and the checks of the chain
- [infrastructure/bootstrap_seed.md](infrastructure/bootstrap_seed.md): zero-tool Trusting-Trust seed chain (`hex0 -> hex2 -> m0 -> fm0`) for Linux ELF64 and Windows PE32+ with W^X sections and `certutil -decodehex` cold-start
- [infrastructure/selfhost.md](infrastructure/selfhost.md): the pure-Formula compiler (`src/`), its five modules, 212/212 suite parity, and the debug + `--release` fixed-point bootstrap (`stage2 == stage3`, `stage3_release == stage4_release`)
- [infrastructure/documentation.md](infrastructure/documentation.md): compiler-backed doc facts (`formula docs`), lexer token spans (`formula tokens`), doc comments, runnable examples, and the static reference generator
- [refused_forms.md](refused_forms.md): LLVM, a C backend, QBE as it is, a garbage collector, exceptions, a second language for the build
