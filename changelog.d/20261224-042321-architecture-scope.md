type: Fixed

**Check amd64 scopes in nested branches.** An `#if` at the start of an `else` block no longer hides the scope of later declarations or `#insert` directives. Long conditions and expressions before x86 calls no longer crash the checker.
