type: Fixed

**Slice-to-pointer diagnostics**: The compiler reports a type error for a direct slice-to-pointer conversion instead of failing internally. Use `raw_data` to obtain the data pointer.
