type: Added

**Processor intrinsics**: `intrinsics.x86_xgetbv(register)`, `x86_rdrand()` and `x86_rdseed()`, each with its results in registers, as modus reads them; at compile time they stop the run, since their values depend on the host. A local polymorphic procedure in an instance no longer stops the compiler.
