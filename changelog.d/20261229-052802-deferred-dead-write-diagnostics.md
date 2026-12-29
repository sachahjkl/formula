type: Fixed

**Dead-write diagnostics in deferred code**: A0002 respects source reads before jumps in assignment targets. It omits replacement notes for locals that deferred code can overwrite.
