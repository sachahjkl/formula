type: Fixed

**Shared writes in parallel loops**: The compiler checks assignments and builtin `copy` destinations against each enclosing parallel loop. It rejects writes to global and static bindings through iteration references. An assignment or address taken from an index invalidates separation based on that index.
