type: Fixed

**Windows release build crash and parallel typecheck data races**: route Windows memory primitives through Formula's own scalar routines (`-fno-builtin`) and pre-commit small arena allocations (<= 64 KiB) so MSVC CRT's AVX2 `memcpy`/`memset` never fault into VEH with live upper `ymm` registers, and synchronize `jobs_run`, type interning, procedure registration, and procedure group calls so parallel speculative checking is ThreadSanitizer-clean.
