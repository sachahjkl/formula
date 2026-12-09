type: Fixed

**`target op= f()` keeps a write of `f` to the target**: the right side runs before the read of the target, so a call that writes the target through a pointer is not lost. Release builds read the target first, and debug builds did so for 128-bit integers.
