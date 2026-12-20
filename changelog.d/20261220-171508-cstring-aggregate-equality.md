type: Fixed

**CString equality**: Constant comparisons and comparisons of records, arrays, and union payloads compare `cstring` values by their bytes up to the first NUL. Two nil pointers are equal, and a nil pointer differs from an empty string.
