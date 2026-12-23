type: Fixed

**Constant bit fields preserve wide enumeration members.** An implicit member such as `.Value` now keeps its high bits in fields wider than 64 bits, including nested constants and constants accessed by address.
