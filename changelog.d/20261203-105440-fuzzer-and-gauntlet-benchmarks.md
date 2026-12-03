type: Added

**Crash and differential fuzzer plus 12-benchmark compiler gauntlet**: added `odin run tools/formula -- fuzz [--count N] [--seed S] [--sanitize]` testing ASan+UBSan crash safety, `debug == release == #run == chibicc` execution, and parallel schedule determinism, along with twelve adversarial benchmarks in `benchmarks/`.
