type: Fixed

**Dead-write warnings in deferred code**: A read after a local `break` in a `defer` now counts even if an earlier `defer` stops the enclosing scope's exit.
