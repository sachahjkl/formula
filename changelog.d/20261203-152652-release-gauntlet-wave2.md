type: Changed

**Faster release code across all 12 gauntlet benchmarks**: release mode now folds character-class and range branches, collapses phi-only join ladders, replaces unsigned 64-bit constant division with magic multiplies, strength-reduces non-power-of-two struct strides, removes range-proven shift guards, and improves x86-64 `lea`/`test` selection, branch layout, and register allocation (`json_scan` 1.54x to 0.96x, `sroa_alias` 1.33x to 1.08x, and `bitpack` 1.23x to 1.09x against `clang -O3 -march=x86-64`, putting all 12 gauntlet benchmarks within 0.54x to 1.12x).
