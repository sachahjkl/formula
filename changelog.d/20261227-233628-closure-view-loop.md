type: Fixed

**Closure checks follow reassigned slices across loop iterations.** The checker now rejects returns that let a local capture escape through a later slice access. A loop keeps its original input when its body reassigns the slice.
