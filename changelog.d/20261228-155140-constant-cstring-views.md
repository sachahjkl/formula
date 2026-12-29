type: Fixed

**Lengths of constant cstrings.** Converting a short view of a constant field to `cstring` uses terminated storage in native code and in `#run`. Constant length queries reject backing storage without a NUL during declaration checking.
