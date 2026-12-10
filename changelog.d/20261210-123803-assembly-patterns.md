type: Added

**A test file can check the machine code of a procedure**: `// asm release: cmp r11d, [r10 + r8 * 4]` and `// asm release not: jmp` above a procedure hold or fail on its disassembly, with the rules of the `// ir:` patterns, and a failure prints the disassembly of the procedure.
