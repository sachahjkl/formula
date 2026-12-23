type: Fixed

**Workspace messages wait for initializers and defaults.** In Add and Modify modes, later code can supply missing names for mutable globals, parameter defaults and context defaults. The compiler reports unresolved names and rejects context fields added after the first `Typechecked_All`.
