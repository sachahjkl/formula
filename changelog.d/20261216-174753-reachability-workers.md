type: Changed

**Fewer thread starts during compilation.** Large builds reuse workers when finding reachable procedures. Procedures with default arguments can now join the parallel walk.
