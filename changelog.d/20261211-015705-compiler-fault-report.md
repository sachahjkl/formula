type: Fixed

**A fault of the compiler gives its report and exits with 1**: `error: formula can't finish the command because of a bug in formula. Your code is not the cause.`, then where to report it and the line of the compiler that stopped. Before, a fault on a worker thread, as each file of `formula test` compiles on one, stopped the compiler on an illegal instruction with no text, and a fault on the main thread printed one line, then stopped on an illegal instruction. `intrinsics.trap_lowering()` makes such a fault on purpose, for the tests of the report.
