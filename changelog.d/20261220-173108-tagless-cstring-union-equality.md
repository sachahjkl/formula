type: Fixed

**CString equality in tagless unions**: `Maybe(cstring)` and other tagless unions with a `cstring` payload compare bytes through the first NUL. A null payload still differs from an empty string.
