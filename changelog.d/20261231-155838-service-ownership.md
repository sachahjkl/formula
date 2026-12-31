type: Added

**Check provider lifetimes.** The compiler rejects references to borrowed provider state that escape the binding. Use a scoped carrier to select a checked callback and its state at runtime.
