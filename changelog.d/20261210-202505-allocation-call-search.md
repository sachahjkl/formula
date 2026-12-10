type: Changed

**Faster debug builds**: the register allocation finds the first call past the start of each value once, where it searched the calls twice. A debug build of the compiler runs 1.1% fewer instructions.
