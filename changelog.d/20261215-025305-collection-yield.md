type: Added

**Computed arrays from fixed arrays**: Use `int.[for row in rows yield row.x]` to build an array with the same length as `rows`. The loop reads each element when it reaches it, like an ordinary `for` loop. Add a second binding to use the element index.
