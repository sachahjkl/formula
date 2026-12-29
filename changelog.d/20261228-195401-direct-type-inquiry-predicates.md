type: Fixed

**Predicates in direct calls from type inquiries**: A direct call reuses the accepted `where` decision for its call site and specialization. The value check no longer repeats the predicate's effects.
