type: Changed

**Fewer reloads under register pressure.** Optimized amd64 code can reuse an integer after saving it to the stack, even across independent arithmetic.
