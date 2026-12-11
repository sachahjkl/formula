type: Fixed

**Check `bit_set` literal members against the set's declared range.** Out-of-range constant members and range bounds in `bit_set` literals (both at module scope and inside procedures) now report a checker error instead of leaving a constant untyped and stopping lowering.
