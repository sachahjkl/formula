type: Fixed

**`transmute` in `#run` reads the bytes of each shape**: between a union and bytes, a record and an array or an integer, or bytes and an integer, `#run` gave the value of the source or an error (`transmute(u32)[4]u8{3, 0, 4, 0}` was 0, `transmute(Pair)u64(...)` a record with no fields), where the code gave the bytes. A `transmute` of a string or a slice to another shape is the error of an address in bytes.
