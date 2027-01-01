type: Fixed

**Test commands use the same configuration.** `formula test` now sets `TEST=true` for discovery, code checks and execution, as `formula build --test` does. An explicit `--define TEST=false` still takes precedence. The LPF snapshot tests can find the compiler's library outside the installation directory.
