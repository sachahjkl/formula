type: Fixed

**A `b64` in a WASM module is valid**: each module of the WASM target with a local, a parameter, a field or an element of the type `b64` was invalid, as a test of it was an `i64`. A boolean of each size is now an `i32` of WASM, and a `b64` takes 8 bytes in memory.
