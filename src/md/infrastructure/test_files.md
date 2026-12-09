# The test files

Status: **Implemented.** The runner is `formula test` (`src/driver/test_runner.fm`). Decided to go: [tests_as_code.md](tests_as_code.md) replaces these directives with tests that are code, after the deletion of the AST backend.

## Purpose

Each file of `tests/` states what it checks in directives, and the runner verifies each one. A directive that the runner does not verify is a comment that looks like a test: it passes whatever the compiler does.

## The directives

- **`// run: call() == value`**: the harness calls the procedure and compares the result. All the `// run:` lines and the `@(test)` procedures of a file run in one process.
- **`// trap: call() "message"`**: the call must trap, and the handler of the context (`context.assertion_failed`) must get the message first. Without a message, the handler must only run. **`at procedure:line`** after the message makes the handler check the place too: the procedure and the line that the source of the check names, also when release inlines it into another procedure. Each `// trap:` line runs in a process of its own, as a trap ends its process. The handler of the harness ends the process with a Linux system call, so these lines run on a Linux host only.
- **`// error: L:C: message`, `// error: L:C` or `// error: text`**: the check of the file must fail, and its output must hold each expectation: `file:L:C: error: message` for a place, else the text anywhere in the output.
- **`// fault: why`**: the file shows a known fault of the compiler. The file must fail; the runner hides its failure, prints the reason and counts the file as passed. When the file passes, the runner fails until the line goes. Each fault has its entry in `ROADMAP.md`.
- **`// code: name`** names a procedure that must exist in the file; **`// host: linux`** keeps a file to Linux hosts.

## Subtleties

- **The place of an error is a fact that the test checks.** A test that points at the wrong token checks a wrong behaviour: before its expectation changes, the place must be the construct that the test is about.
- **`// trap:` replaces the handler that ends the process.** A test that needs a trap must not write its own handler with a system call: one file then tests one trap only, and a missing call of the handler looks like a pass.
- **The old runner accepted any error.** Until 2026-12-09, `// error:` passed on the first error of any kind. 50 of the 80 negative tests no longer produced their error: their texts came from the C compiler, and 11 of them showed real faults (now `// fault:` lines) or no longer tested anything.

## Refused forms

- **Accept the current messages for each failing negative test.** A test that the compiler fails for a reason of the compiler is a fault, not a stale text; `// fault:` keeps it visible.
- **Move the known faults out of `tests/`.** A test that does not run is forgotten; a `// fault:` line runs it each time and says when the fault is gone.
