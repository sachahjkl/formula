type: Fixed

**`formula report` reads no freed text and writes smaller cases**: after the first removal that a pass of its reduction kept, the next candidates of the pass cut spans of a text that the heap had freed; now each pass reads a copy. The reduction also removes a statement that is a call alone, replaces a call by `0` and an `if` or a `for` by its statements, and no longer retries the larger expressions after each replacement: a generated program of 387 lines reaches 41 lines in 1,186 tries, where the old passes spent 600 tries to reach 95 lines.
