type: Changed

**Reuse more call checks after an edit.** Perf can reuse generic parameter patterns for concrete arguments and ordinary slices. It can also replay direct calls without results after checking their target, signature and effects.
