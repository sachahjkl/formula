# Roadmap

Each step adds one capability to a compiler that works, and has the measures that decide it. The budget is [src/md/infrastructure/speed_budget.md](src/md/infrastructure/speed_budget.md).

## Now

- **One IR for every path**: debug, release, `#run` and WASM read the same SSA IR, so they agree by construction and a new construct is written once. The plan removes the AST backends in six measured steps ([src/md/infrastructure/one_ir.md](src/md/infrastructure/one_ir.md)).

## Next

- **Tests as code**: `@(test)` procedures replace the comment directives, a trap runs in a child process on each system, and the errors of a negative test sit as annotations on their lines, so a misspelled test fails to compile and no line number drifts ([src/md/infrastructure/tests_as_code.md](src/md/infrastructure/tests_as_code.md)).
- **The faults that the negative tests show**: nine files of `tests/` carry a `// fault:` line ([src/md/infrastructure/test_files.md](src/md/infrastructure/test_files.md)): `#run` calls no handler of the context and reports a vague error after a failed `#run` (`error_assert_handler`, `error_bounds_handler`); the places of errors in `#code` and `#insert` text (`error_code_place`, `error_insert`); the `where` clause of a struct against an interface (`error_interfaces`); `map[K]V` (`error_map`); unused and unreachable cases (`error_match_binding`); errors of an inner workspace (`error_messages_wait`).
- **The diagnostics of the C compiler**: `help: did you mean ...` for a misspelled name, notes on the fields of a record, the range of an integer type, the case that a match misses or that matches everything, the type that a message names, and the hints of `--impure` and `#collection`. The self-hosted compiler lost them; `tests/error_help.fm` checks the first ones ([src/md/features/diagnostics.md](src/md/features/diagnostics.md)).
- **A tracking allocator in `std:memory`**: `memory.Tracking_Allocator` wraps another allocator and records each live allocation with the place of its call; a program installs it with `push_context` and asks it for the allocations that it did not free and the frees of pointers that it never gave. It is opt-in: no build mode wraps an allocator on its own ([src/md/features/context.md](src/md/features/context.md)).
- **One writer for each output format**: the compiler writes ELF, PE32+, COFF and `.module` with its own code (`src/codegen/elf_obj.fm`, `pe.fm`, `coff_obj.fm`, `modus.fm`), and the library writes ELF and PE again for build programs (`std:binary/elf`, `std:binary/pe`). The compiler must use the writers of the library, and `src/md/infrastructure/outputs.md` must say so; today it says that the compiler writes no format.
- **Backends behind one machine table**: the lowering emits generic operations, a legalization and a selection for each backend read a `Machine` table instead of x86 facts, and an arm64 stub builds each test up to the selection, so no shared stage depends on x86 again ([src/md/infrastructure/backends.md](src/md/infrastructure/backends.md)).
- **`x86_*` intrinsics only in amd64 scopes**: a call of `x86_cpuid` or another x86 intrinsic outside a scope that only amd64 builds is an error on each build, not only on an arm64 build ([src/md/infrastructure/backends.md](src/md/infrastructure/backends.md)).
- **The compiler as a library**: the `formula:` collection gives other programs the checker, the IR and the backends, with no promise of stability; `std:arch/*` and `std:binary/*` give the encoders and the writers with the promise of the library ([src/md/infrastructure/backends.md](src/md/infrastructure/backends.md)).
- **Bounds checks on WASM**: the WASM backend checks neither the indexes nor the slices. Step 6 of [src/md/infrastructure/one_ir.md](src/md/infrastructure/one_ir.md) gives WASM the checks of the IR.
- **Thread-local storage in executables**: a standalone executable puts each `@(thread_local)` variable in `.bss`, and `std:threads` starts a thread with `clone` and no `CLONE_SETTLS`, so all threads share one copy (`os.default_temp_arena`, `fiber.current_fiber_tls`). Only `--emit-obj` gets real TLS. The executable must carry a TLS template, the startup must give the main thread its block, and each new thread must get its own (Linux `CLONE_SETTLS`, a TLS directory in PE32+).
- **An allocator for `#run`**: compile-time code gets the defaults of the context, so an allocation through the heap of `std:os` is a system call, which pure `#run` refuses. [src/md/features/context.md](src/md/features/context.md) gives `#run` the arena of the compile-time memory; step 5 of [src/md/infrastructure/one_ir.md](src/md/infrastructure/one_ir.md) builds it with the interpreter of the IR.

## Later

- **The native chain on Modus**: run the Formula compiler directly as a native Modus module built by the `chibicc` bootstrap chain; the Modus image it builds equals the image built on Linux ([src/md/infrastructure/bootstrap.md](src/md/infrastructure/bootstrap.md)).

## Maybe

- **Native execution of pure compile-time code**: opt-in `--impure` already JIT-compiles `#run` to native x86-64 under W^X for interactive host tools such as `examples/visualiser/`; accelerating pure `#run` waits for a measure that shows the SSA interpreter above 10% of a Modus build ([src/md/features/metaprogramming.md](src/md/features/metaprogramming.md)).
- **ARM64**: the module contract of Modus names it as a second target. Waits for a decision of the owner after the x86-64 switch; the stub of [src/md/infrastructure/backends.md](src/md/infrastructure/backends.md) keeps the shared stages ready for it.
- **A debug backend in one pass** (the form of TPDE, 2025) or **copy-and-patch stencils**: contradicts [src/md/infrastructure/compiler_architecture.md](src/md/infrastructure/compiler_architecture.md), "Refused forms". Waits for a measure showing code generation above half of a 16-thread Modus debug build.
- **Incremental builds by declaration**: contradicts [src/md/infrastructure/compiler_architecture.md](src/md/infrastructure/compiler_architecture.md), "Refused forms". Waits for a measure showing a 16-thread Modus debug build above 2 s.
- **The checker writes the IR** (the form of SemIR of Carbon): waits for a measure showing lowering above 15% of a debug build.
