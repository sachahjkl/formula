type: Fixed

**Shifts after an untyped rotation keep all 128 bits.** Without a concrete integer context, the rotation uses `int` and its result stays untyped. In native code and in `#run`, `(((1 <<< 1) << 65) >> 64) +| 0` now gives 4.
