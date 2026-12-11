type: Fixed

**Check untyped integer constants against 64-bit types and constant names.** Literals, unary/binary/shift expressions, and local, module, and imported untyped constant names are now range-checked with full 128-bit precision against 64-bit and narrower integer types (for example `x: u64 = 0x1_0000_0000_0000_0000`, `x: i64 = 0xFFFF_FFFF_FFFF_FFFF`, `x: u64 = -1`, and `y: u8 = C` with `C :: 300`).
