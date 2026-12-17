type: Changed

**Fewer stack accesses in loops under register pressure.** Release builds can reuse disjoint register intervals and share a stack slot across a loop back edge.
