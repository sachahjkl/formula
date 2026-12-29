type: Fixed

**Reading a note count leaves the workspace unchanged.** During `.Parsed`, `compiler.declaration_note_count` counts the notes without running them. An overload constraint can read the count before the workspace checks or replaces the declaration.
