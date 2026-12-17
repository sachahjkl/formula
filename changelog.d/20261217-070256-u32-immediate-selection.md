type: Changed

**Faster arithmetic with constant `u32` operands on AMD64**: The compiler encodes all 32-bit constants directly in arithmetic instructions and can add an offset to a separate register in one instruction.
