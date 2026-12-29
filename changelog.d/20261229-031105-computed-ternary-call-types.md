type: Fixed

**Computed array branch types**: The compiler checks both ternary arms against the known results of guarded procedure calls. Empty arrays and unused arms also get this check, including values supplied by blocks and aggregate literals.
