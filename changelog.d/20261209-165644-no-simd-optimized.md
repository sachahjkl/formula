type: Fixed

**`--no-simd` builds**: a `--no-simd` build now gets the code of the other builds, with no vector instruction that the source does not ask for. Of the test files of the compiler that failed under `--no-simd`, 51 of 55 now pass in debug and 48 of 52 in `--release`.
