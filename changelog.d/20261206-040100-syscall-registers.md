type: Fixed

**A system call in the release mode**: a value that lives across `intrinsics.syscall` no longer stays in a register that the arguments of the call overwrite, so code that makes two system calls gives the right result.
