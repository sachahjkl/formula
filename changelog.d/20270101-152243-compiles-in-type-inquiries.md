type: Fixed

**Compilation probes inside type inquiries.** `compiles` now checks the body of a new specialization inside `typeid_of`. A call with an incompatible calling convention makes the probe return `false`.
