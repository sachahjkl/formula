type: Fixed

**Variadic type inference**: Ordinary procedures and `#expand` infer `..$T` from individual elements or a named or spread slice. A later concrete element can supply the type for an earlier argument that needs context.
