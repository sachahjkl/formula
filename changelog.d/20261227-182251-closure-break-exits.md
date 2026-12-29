type: Fixed

**Closure values after a loop**: The compiler accepts a returned callback when a loop must run and every break replaces its local capture. It also checks replacements made by deferred assignments.
