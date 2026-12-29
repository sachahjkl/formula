type: Fixed

**Free operators keep fractional results in numeric `#run` calls.** With an `f32` parameter, `#run(min(1 / 2, 1))` now gives 0.5. The same rule applies to `max`, `clamp` and `abs`.
