type: Fixed

**Closure capture checks in assignments**: The compiler follows assignment order when the source redirects a pointer or a later target reads an earlier write. The same check applies when a deferred assignment runs, including tuple and comma-ok assignments.
