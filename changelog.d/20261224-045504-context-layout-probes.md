type: Fixed

**Wait for the complete context layout.** Conditions now use the final size of `Context`, including through aliases, constants and enclosing records. A field whose layout needs a context member reports a circular dependency.
