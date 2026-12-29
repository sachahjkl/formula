type: Fixed

**Names in record patterns**: `Point{y}` binds the value of field `y` even when an outer declaration has that name. In a type switch with patterns, the default binds the whole union.
