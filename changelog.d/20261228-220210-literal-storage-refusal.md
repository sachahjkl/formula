type: Fixed

**Storage failures in baked literals.** If the checker cannot keep a literal argument, it discards the incomplete specialization. A failed allocation in an outer constraint now reports one storage error at the call site.
