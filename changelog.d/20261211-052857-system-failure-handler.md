type: Changed

**A failed check writes what failed and where on Linux and Windows**: a program with no `#context_default assertion_failed` writes `file:line:column: error: message` and the procedure to the standard error, then traps, where it stopped with no text. A program's own handler replaces it, and a program of a freestanding target still traps with no text.
