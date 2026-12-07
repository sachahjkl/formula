# Roadmap

Each step adds one capability to a compiler that works, and has the measures that decide it. The budget is [src/md/infrastructure/speed_budget.md](src/md/infrastructure/speed_budget.md).

## Now

- **The typecheck by units and parallel declarations**: pending structural types for bodies, parallel Pass 2 procedure declarations with zero-copy field slabs, and missing names as waits exist with bit-identical output at any thread count; next, a checker that yields in place if a measure shows restarts above a tenth of the check ([src/md/infrastructure/units.md](src/md/infrastructure/units.md)).

## Next

## Later

- **The native chain on Modus**: run the Formula compiler directly as a native Modus module built by the `chibicc` bootstrap chain; the Modus image it builds equals the image built on Linux ([src/md/infrastructure/bootstrap.md](src/md/infrastructure/bootstrap.md)).
- **The rest of the release mode and the debug objects**: live-range splitting around loops and the Modus debug object writer ([src/md/infrastructure/compiler_architecture.md](src/md/infrastructure/compiler_architecture.md)); preheaders for multi-entry loops are implemented. Measures: identical code bytes with and without debug information.
- **AVX-512 selection**: enable when a vector loop of Modus measures a gain over AVX2.

## Maybe

- **Native execution of pure compile-time code**: opt-in `--impure` already JIT-compiles `#run` to native x86-64 under W^X for interactive host tools such as `examples/visualiser/`; accelerating pure `#run` waits for a measure that shows the SSA interpreter above 10% of a Modus build ([src/md/features/metaprogramming.md](src/md/features/metaprogramming.md)).
- **ARM64**: the module contract of Modus names it as a second target. Waits for a decision of the owner after the x86-64 switch.
- **A debug backend in one pass** (the form of TPDE, 2025) or **copy-and-patch stencils**: contradicts [src/md/infrastructure/compiler_architecture.md](src/md/infrastructure/compiler_architecture.md), "Refused forms". Waits for a measure showing code generation above half of a 16-thread Modus debug build.
- **Incremental builds by declaration**: contradicts [src/md/infrastructure/compiler_architecture.md](src/md/infrastructure/compiler_architecture.md), "Refused forms". Waits for a measure showing a 16-thread Modus debug build above 2 s.
- **The checker writes the IR** (the form of SemIR of Carbon): waits for a measure showing lowering above 15% of a debug build.
