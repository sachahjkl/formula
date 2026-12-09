type: Fixed

**Assignments to `Atomic(T)` are atomic**: `x += v`, `x -= v`, `x &= v`, `x |= v` and `x ~= v` on an `Atomic(T)` are one locked instruction, the other `op=` operators a loop of compare-exchange, and `x = v` a sequentially consistent store, as `.store()`. Before, the compiler wrote them as a plain read, operation and write, so two threads could lose an update.
