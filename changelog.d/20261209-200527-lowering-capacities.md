type: Fixed

**No count in a valid procedure stops the compiler**: more than 64 live `defer` statements or pushes of the context, 33 nested loops, 17 names in one declaration, 17 nested `#expand` bodies, 9 nested `#threaded switch` statements, 5 nested `#soa` references, a `#soa` record of more than 32 fields, or more than 1,024 locals stopped the build with an internal error; each now compiles in debug and release builds.
