type: Fixed

**Reported user errors at the exact source entry when the type, symbol, field, or local tables fill, and fixed type-interning hangs above 262,144 types.** Overflowing `CAP_TYPES`, `CAP_SYMBOLS`, `CAP_FIELDS`, or `CAP_LOCALS` now emits a diagnostic at the declaration, field, type, or local that fills the table instead of panicking with an internal error, and `TYPE_INTERN_BUCKETS` is enlarged from 262,144 to 1,048,576 in demand-zero virtual memory so large programs never stall in open-addressing probes.
