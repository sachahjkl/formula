type: Fixed

**Returns from specialized procedures**: The compiler rejects a checked generic instance if a path reaches its closing brace without returning a result. A `compiles` probe of such a call gives false.
