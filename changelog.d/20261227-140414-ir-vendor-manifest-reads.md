type: Fixed

**Dependency manifest reads during IR rewrites**: `formula test --write-ir` keeps a selected source unchanged when a dependency's `collections.lex` is a hard link to it. This applies even when the compiler rejects the manifest.
