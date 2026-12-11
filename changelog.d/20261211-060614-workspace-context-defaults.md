type: Fixed

**A workspace of `workspace_begin` checks the defaults of the context**: a build program whose workspace compiled a program with a `#context_default` and a `main` got a failed workspace, as the start of the program could not lower the default.
