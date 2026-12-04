type: Fixed

**Directory `formula run <dir> <proc>`, float `abs`, and polymorphic procedure literals:** `formula run <dir> <proc>` now loads directory modules in the self-hosted CLI driver; the bootstrap compiler now handles `abs(f32)`/`abs(f64)` and preserves distinct specialized procedure literals across polymorphic instantiations.
