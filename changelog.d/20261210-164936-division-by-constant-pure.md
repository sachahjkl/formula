type: Changed

**Faster code for a division by a constant in release**: an integer division or remainder by a constant that is not 0, and not -1 when signed, cannot fault, so the optimizations move it and remove it as any other operation: a division that a loop does not change leaves the loop, and a remainder that nothing reads goes. `index % 2 == 0` no longer leaves an `idiv` in the loop of `fannkuch`, which runs 1.8% fewer instructions and 2.8% fewer cycles.
