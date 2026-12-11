type: Fixed

**A distinct record keeps its fields**: `meters.y` and `Meters{x = 1}` of `Meters :: distinct Point` read and write the fields of `Point`, where the check refused them.
