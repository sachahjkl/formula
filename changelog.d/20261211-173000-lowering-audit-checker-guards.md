type: Fixed

**Close six groups of lowering-audit checker holes and tighten 64-bit constant check fast paths.** The checker now refuses invalid `Atomic(T)` element types (floats, structs, vectors, 128-bit, big-endian), arithmetic/ordering/checked operators on big-endian integer types, multi-target compound assignments (`a, b += 3, 4`), range cases/patterns on strings or big-endian types, `break`/`continue`/`or_break`/`or_continue` inside `defer` or switch headers without an enclosing loop, and element-wise slice operators on 128-bit integer slices.
