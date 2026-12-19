type: Fixed

**Circular compile-time constants**: The compiler reports a constant that reads itself during `#run`, including through an index. A duplicate declaration keeps its own diagnostic.
