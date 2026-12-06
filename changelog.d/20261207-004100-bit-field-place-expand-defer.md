type: Added

**`bit_field` types, `#place` overlaid struct views, and caller-scoped `defer` in `#expand`**: Formula now supports typed LSB-first `bit_field` backing integers (`u8`..`u128`, `i8`..`i128`, and explicit-endian `u16le`..`i64be`) with signed/unsigned/bool/enum fields, `#place target; field: T` overlaid struct views, and caller-scoped `defer` execution inside `#expand` procedures across AST codegen, Braun SSA `--release` / `--cpu=x86-64-v3`, and `#run`.
