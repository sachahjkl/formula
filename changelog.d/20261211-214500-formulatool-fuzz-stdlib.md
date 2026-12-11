type: Added

**Standard library fuzz command (`formulatool fuzz-stdlib`)**: adds `formulatool fuzz-stdlib [--count N] [--seed S] [--only <target>] [--list] [--release]`, which runs deterministic SplitMix64 fuzz tests across 43 untrusted-input boundaries in `library/` inside an isolated child binary with a bounded 512 KiB per-case arena, bisecting any crash or invariant failure to its exact seed and dumping the triggering bytes to `build/fuzz_stdlib/findings/`.
