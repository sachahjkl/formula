type: Changed

**Tighter loops in the release mode**: a comparison that picks a value becomes one `cmp` and one `cmov`, with no `setcc` and no `test`, and a float constant or a 64-bit constant that a loop reads loads once before the loop. A loop of clamps runs in a third fewer cycles.
