type: Fixed

**Builtin aliases in generated conditions**: If a generated `#if` reads a builtin through an alias and then shadows it, the compiler reports E7016 at the alias. This also applies when the condition waits for another declaration.
