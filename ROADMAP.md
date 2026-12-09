# Roadmap

Each step adds one capability to a compiler that works, and has the measures that decide it. The budget is [src/md/infrastructure/speed_budget.md](src/md/infrastructure/speed_budget.md).

## Now

- **One IR for every path**: debug, release, `#run` and WASM read the same SSA IR, so they agree by construction and a new construct is written once. The plan removes the AST backends in six measured steps ([src/md/infrastructure/one_ir.md](src/md/infrastructure/one_ir.md)).

## Next

- **The faults that the negative tests show**: ten files of `tests/` carry a `// fault:` line ([src/md/infrastructure/test_files.md](src/md/infrastructure/test_files.md)): `#run` calls no handler of the context and reports a vague error after a failed `#run` (`error_assert_handler`, `error_bounds_handler`); the places of errors in `#code` and `#insert` text (`error_code_place`, `error_insert`); the `where` clause of a struct against an interface (`error_interfaces`); `map[K]V` (`error_map`); unused and unreachable cases (`error_match_binding`); errors of an inner workspace (`error_messages_wait`). `error_match_variable` waits for a decision: a variable in a pattern binds or compares.
- **The diagnostics of the C compiler**: `help: did you mean ...` for a misspelled name, notes on the fields of a record, the range of an integer type, the case that a match misses or that matches everything, the type that a message names, and the hints of `--impure` and `#collection`. The self-hosted compiler lost them; `tests/error_help.fm` checks the first ones ([src/md/features/diagnostics.md](src/md/features/diagnostics.md)).
- **A leak report in debug builds**: `memory.Tracking_Allocator` wraps an allocator and records each live allocation with the place of its call; a debug build wraps the allocator of the context with it and, at the exit of `main`, prints each allocation that the program did not free and each free of a pointer that it never gave. The design must first choose the allocator to wrap, as the default `context.allocator` is nil today.

## Later

- **The native chain on Modus**: run the Formula compiler directly as a native Modus module built by the `chibicc` bootstrap chain; the Modus image it builds equals the image built on Linux ([src/md/infrastructure/bootstrap.md](src/md/infrastructure/bootstrap.md)).

## Maybe

- **Native execution of pure compile-time code**: opt-in `--impure` already JIT-compiles `#run` to native x86-64 under W^X for interactive host tools such as `examples/visualiser/`; accelerating pure `#run` waits for a measure that shows the SSA interpreter above 10% of a Modus build ([src/md/features/metaprogramming.md](src/md/features/metaprogramming.md)).
- **ARM64**: the module contract of Modus names it as a second target. Waits for a decision of the owner after the x86-64 switch.
- **A debug backend in one pass** (the form of TPDE, 2025) or **copy-and-patch stencils**: contradicts [src/md/infrastructure/compiler_architecture.md](src/md/infrastructure/compiler_architecture.md), "Refused forms". Waits for a measure showing code generation above half of a 16-thread Modus debug build.
- **Incremental builds by declaration**: contradicts [src/md/infrastructure/compiler_architecture.md](src/md/infrastructure/compiler_architecture.md), "Refused forms". Waits for a measure showing a 16-thread Modus debug build above 2 s.
- **The checker writes the IR** (the form of SemIR of Carbon): waits for a measure showing lowering above 15% of a debug build.
