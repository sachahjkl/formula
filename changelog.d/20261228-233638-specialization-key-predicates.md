type: Fixed

**Overload selection for compile-time arguments**: The compiler uses complete specialization keys in `where` clauses before running an argument. It excludes candidates whose predicates must read an optional parameter kept at runtime.
If `compiles` or `is_constant` needs a pending argument, the compiler retries the predicate when the argument is available.
