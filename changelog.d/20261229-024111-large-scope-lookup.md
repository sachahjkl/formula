type: Fixed

**Local lookups in large procedures**: Local name lookups stay indexed when more than 65,534 bindings are in scope. Returning from a large block keeps the index active.
