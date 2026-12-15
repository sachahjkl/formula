type: Added

**Inferred bracket literals.** Write `[1, 2, 3]` without a destination type to create a `[3]int`. Each literal infers one element type, including when its elements are arrays. A bare `for` can iterate over the literal directly.
