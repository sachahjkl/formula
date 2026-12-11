type: Changed

**Cleaner bootstrap layout, naming, and build output.** The zero-C bootstrap now lives directly under `bootstrap/` (`hex0 -> hex2 -> m0 -> proto -> bridge -> seed -> bootstrap`), builds verified compilers straight to `build/formula` and `build/formula-debug` with intermediates under `build/bootstrap/`, captures negative seed test output so passing builds stay clean, and prints next-step commands when `bootstrap.sh`, `bootstrap.ps1`, or `formulatool build` finishes.
