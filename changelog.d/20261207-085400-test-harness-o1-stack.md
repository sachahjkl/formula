type: Fixed

**O(1) stack frame for `--test` harnesses**: `formula build --test` now stores all `@(test)` descriptors in a static `.rodata` table and executes them in a single loop instead of unrolling every test into `__formula_main`, reducing the `__formula_main` stack frame on 750-test suites from over 1.2 MiB (`STATUS_STACK_OVERFLOW` on Windows) to a constant 2,464 bytes (2,720 bytes with `--release`) and removing the fixed 2,048-test cap.
