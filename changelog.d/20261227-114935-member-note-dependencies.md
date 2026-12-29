type: Fixed

**Dependencies between notes.** A note can read a later member's notes. Reading a name or index alone no longer triggers a cycle. If a note depends on its own list, the compiler reports E6077.
