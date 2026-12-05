type: Fixed

**SROA struct padding zeroing in `--release`**: `emit_sroa_materialize_range` zeroes uncovered padding bytes when materializing a scalar-replaced struct into memory, preventing uninitialized stack garbage from corrupting raw-byte map keys such as `Elide_Key`.
