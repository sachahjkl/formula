type: Fixed

**Release codegen fixes for `[^][N]T`, `raw_data(^[N]T)`, shadowed locals, and empty `{}` zeroing**: Fixed four `--release` bugs exposed by Modus OS: multi-pointer indexing/slicing `[^][N]T` now uses the full `[N]T` stride, `raw_data(ptr)` handles register-allocated pointers to arrays/slices, constant folding no longer misinterprets local variables shadowing primitive type names (such as `byte`), and `lhs = {}` zeroes large aggregates in place with zero temporary stack space.
