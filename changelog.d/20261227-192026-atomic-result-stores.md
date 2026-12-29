type: Fixed

**Assign multiple atomic values in order.** Each assignment to an `Atomic(T)` in a list now uses the same sequentially consistent store as a single assignment. A returned value can initialize an atomic binding, argument or array element.
