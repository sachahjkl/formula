# Tests as code

Status: **Decided on 2026-12-09 (the owner approved each point), not implemented.** It starts now that step 4 of [one_ir.md](one_ir.md) has deleted the AST backend. Until it is implemented, [test_files.md](test_files.md) describes the directives of today.

## Purpose

- **A test is code that the compiler checks.** A misspelled test does not compile; it never passes in silence.
- **One test system.** `@(test)` procedures with `std:testing` replace the comment directives; a file no longer mixes two systems.
- **Only what code cannot state stays as data, next to what it describes**: the errors that a file must give sit on their lines.
- **Each test runs on each system that can run its code.** No check depends on a Linux system call in a generated harness.

## Today

Measured on 2026-12-09 over `tests/` and `tests/language/`: 1,292 `// run:` lines in 297 files, 129 `// error:`, 64 `// code:`, 38 `// host:`, 13 `// trap:`, 9 `// fault:`. The runner reads them with string operations and pastes them into a generated harness:

- A misspelled directive (`// rnu:`) checks nothing, and the compiler never checks the text of a directive: its error points into the harness.
- `// error: L:C` and `at procedure:line` name line numbers that move when a line is inserted above.
- `// trap:` ends its process with a Linux system call, so it runs on Linux only.
- `// code:` checks only that its procedure exists; the bytes that some files state are stale (`bytes_copy` in `tests/intrinsics_kernel.fm`).
- `@(test)` with `std:testing` is a second system next to the directives.

## Decisions

| Today | Becomes |
|---|---|
| `// run: f() == 7` | A `@(test)` procedure: `testing.expect_value(t, f(), 7)`, the procedure of `std:testing` that exists. No second name for it. |
| `// trap: f(5) "message" at p:10` | `testing.expect_trap(t, proc() { f(5) }, "message", place)`, with `place` a `Source_Place` value. |
| `// error: 4:18: message` | An annotation on the line of the error: `x := nope // expected-error: this name is not declared`. |
| `// fault: why` | An attribute: `@(test, fault = "why")`. |
| `// code: name` | Deleted. A property of the code is checked on `formula ir`. |
| `// host: linux` | `#+build linux`, which the language has. |

- **`formula test` builds the file, runs its `@(test)` procedures, and compares the errors with the annotations.** A file whose check must fail runs no test.
- **A trap runs in a child process.** The harness starts the test executable again through `std:os` with the filter of tests that exists (`FORMULA_TEST_FILTER`) and a mode that runs one `expect_trap` body. The child installs the handler of the context, which reports the message and the place to the parent and ends the child. The parent compares them with the expectation. So a trap works on each system that `std:os` supports, and a missing call of the handler is a failure, not a pass.
- **The expected place of a trap is a value, not text.** `Source_Place` names the procedure, the file and the line of the check; `#location` of the line of the check gives it, so an inserted line above moves the expectation with the code.
- **An error annotation sits on the line of the error.** `// expected-error: text` matches an error of that line whose message contains the text. A line `// ^` just below gives the column when the column matters: the `^` stands under it. Each error of the check needs an annotation, and each annotation needs its error: an extra error fails the file, as a missing one does. Form of `clang -verify` and of the UI tests of `rustc`.
- **`fault` names a known fault of the compiler.** The test must fail; the runner prints the reason and counts it as passed. When the test passes, the runner fails until the attribute goes. The reason names its entry in `ROADMAP.md`. An error annotation has the same form for a negative test: `// expected-error: text, fault: why`.
- **A property of the code is checked on the IR, with patterns.** Where a property matters (no XMM register under `--no-simd`, a bounds check that release removes), the file states patterns over the output of `formula ir` for one procedure, in the order of the output, with a negative form, as FileCheck does. A command of `formula test` writes the current output into the expectations, for a change that the author reviews. Machine bytes are no stable fact: no test compares them.
- **The migration is one mechanical step.** A command of `formulatool` rewrites `// run:`, `// host:` and most `// trap:` lines, and is removed in the commit that runs it. Each `// error:` line moves by hand to the line of its error: 129 lines.

## Rules that wait for patterns

A mutation of each rule below passes every test file in debug and in release (review of 2026-12-09), and no run test can tell. Each rule says why in a comment at its code; the patterns over `formula ir` are their first tests.

- **SROA keeps a slot with a volatile `Zero`** (`sroa_promote`, `src/ir/opt_sroa.fm`). `#secure secret = {}` of a local leaves a volatile `Zero` of its slot in the release IR. A run cannot see it: when SROA promotes the slot, no store of the secret reaches memory either.
- **A call that takes its result slot as an argument makes the slot escape** (`slot_event_of`, `src/ir/x64_slots.fm`). No source gives that form today ([ir_stack_slots.md](ir_stack_slots.md)), so its test needs IR that the test writes, or a lowering that gives the form.
- **A call into the base of a larger slot writes a part of it** (`slot_event_of` with `X64_Convention.call_result_bytes`). Today a `Zero` of the whole slot comes first, or the other bytes are never read; a pattern over the slot places of `formula --release ir` checks the rule.

## Refused

- **Keep the directives and check their syntax.** The runner would still paste text into a harness, the line numbers would still move, and the two systems would stay.
- **Error expectations in a separate file** (`.stderr` of the UI tests of `rustc`). The expectation then sits away from the line that it describes, and a blessed file accepts an error that nobody read.
- **Compare machine bytes.** Each change of the selector or of the allocator breaks them without a fault.
- **A trap handler that each test writes.** One file could then test one trap only, and a missing call of the handler looks like a pass ([test_files.md](test_files.md), "Subtleties").

## Steps

1. `testing.expect_trap` and the child process of the harness, through `std:os`, on Linux and Windows.
2. The error annotations, `fault` on `@(test)` and on annotations, and the patterns over `formula ir`.
3. The migration of `tests/`, then the removal of the directive parser from `src/driver/test_runner.fm`. This file replaces [test_files.md](test_files.md) as the description of the test files.
