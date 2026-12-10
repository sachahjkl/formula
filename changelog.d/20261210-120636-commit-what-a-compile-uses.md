type: Fixed

**A compile commits only the memory that it uses**: the tables of the checker, the values of `#run` and the arenas of the workers took their largest size at the start, and Windows counts that memory against the commit limit of the machine, so parallel builds and tests stopped with "arena exhausted during #run" or "failed to initialize compiler tables". Each one now commits its pages as it fills: under Wine, a check of a small file commits 40 MiB instead of 1,363 MiB, a build of the compiler 418 MiB instead of 2,014 MiB, and `formula test tests/` 2.6 GiB instead of 41.5 GiB.
