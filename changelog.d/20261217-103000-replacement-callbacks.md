type: Added

**Synchronous callbacks in replacement scopes.** Pass a procedure or a local alias through wrappers that only call or forward it. The compiler selects direct calls and rejects callbacks that can carry the selection out of scope.
