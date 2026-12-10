type: Fixed

**A vector literal of 32 or 64 bytes builds at `--cpu x86-64-v3` and `x86-64-v4`**: `#simd[8]u32{...}` stopped the build with an internal error where the machine holds the vector in one register.
