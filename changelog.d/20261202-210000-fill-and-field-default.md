type: Fixed

**A typed constant fills an array, and a field takes no default value**: `times: [3]u64 = max(u64)` fills each element, as in Odin; a default value on a field of a record, which the compiler ignored, is now an error, as in Odin.
