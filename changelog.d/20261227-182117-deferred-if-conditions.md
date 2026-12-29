type: Fixed

**Conditions in deferred cleanups**: An `if` with a known outcome can clear a local capture before the scope exits. An unknown condition keeps the captures of both paths.
