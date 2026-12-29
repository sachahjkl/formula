type: Changed

**AMD64 instruction encoding.** Check the result of `assembler_emit_instruction` in `std:arch/amd64`. Invalid operand widths, addresses or immediates return `false` and leave the previous bytes intact.
