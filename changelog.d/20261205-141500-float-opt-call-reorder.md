type: Fixed

**Release float reordering across calls.** Prevent `--release` SSE2 commutative reordering and compound float assignments from evaluating operands or address expressions after a sibling call that may clobber caller-saved registers or mutate aliased memory.
