type: Changed

**Fewer loads and moves in release loops**: a load reuses the value of an earlier load or store of the same address when nothing between may write it (a store through a pointer that may be the same memory, or a call, keeps the load), and the phis of a loop share one register with its steps when their live ranges do not meet. `benchmarks/sort` falls from 1,457 M to 1,409 M user cycles (C: 1,375 M) and from 887 M to 737 M uops (C: 764 M).
