type: Fixed

**The seed preserves null string addresses.** Converting a nil `string` constant to `cstring` now returns nil. A view of a terminated literal keeps its address and all bytes after the first zero.
