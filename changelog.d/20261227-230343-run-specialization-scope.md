type: Fixed

**Nested compile-time calls**: A `#run` in a generic call executes once even after a local constant declaration. A discarded `#if` branch no longer triggers specialization.
