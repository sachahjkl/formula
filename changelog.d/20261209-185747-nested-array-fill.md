type: Fixed

**A scalar fills each element of nested arrays**: `grid: [10][20]int = 5` now sets all 200 elements to 5; before, the compiler wrote only some of them.
