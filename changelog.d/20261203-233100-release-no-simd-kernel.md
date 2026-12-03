type: Fixed

**Release `--no-simd` kernel code generation**: `--release --no-simd` no longer lowers 16-byte struct copies into `movdqu` vector instructions in `addresses_fold` and omits inline `.text` switch jump tables so linear kernel disassemblers never decode table data as x87 or SIMD opcodes.
