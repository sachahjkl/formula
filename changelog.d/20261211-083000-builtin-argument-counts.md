type: Fixed

**Each builtin and intrinsic checks its count of arguments**: `intrinsics.simd_extract(v, )`, `simd_replace` with two values, `overflow_mul()`, `assert()`, `type_proc_parameter_count()` and a `syscall` of more than seven values are errors that name the count, where the compiler stopped with an internal error or dropped arguments.
