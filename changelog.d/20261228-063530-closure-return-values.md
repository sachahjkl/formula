type: Fixed

**Nested returns preserve earlier results.** The checker now rejects escaping closures passed through a nested return, `or_return`, or a named result initializer.
