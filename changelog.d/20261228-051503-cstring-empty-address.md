type: Fixed

**Empty cstring addresses.** An untyped empty string constant now keeps the same non-null address as `cstring("")` through aliases, imports and array elements. Direct `#run` calls accept `nil` for a `cstring` parameter and preserve the null pointer.
