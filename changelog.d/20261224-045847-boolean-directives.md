type: Fixed

**Check the boolean result of directive conditions.** `#if` and `#assert` check that each predicate returns one boolean before running it. A pending declaration no longer lets `#if` read a mutable variable. The compiler reports missing names at their use and keeps other operand errors. Resuming a procedure keeps completed conditions.
