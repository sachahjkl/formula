type: Fixed

**Wide vectors at `--cpu x86-64-v3` and `x86-64-v4`**: on a `#simd` of 32 or 64 bytes, `*=` on 64-bit lanes, `&~=`, and a call that returns such a vector wrote 32 or 64 bytes into a place of 16 bytes in the frame, so the program crashed or computed other values. Each lane now gets its value.
