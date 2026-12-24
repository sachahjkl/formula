type: Fixed

**Record defaults can use constants declared later.** Typed and inferred fields now wait for active `#if` and `#insert` declarations. If the name stays unresolved, the compiler reports the missing name once.
