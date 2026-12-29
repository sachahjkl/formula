type: Fixed

**Closure escapes from column loops.** The compiler tracks callbacks in `#soa` arrays, `#aosoa` tiles and column slices. A loop keeps the original descriptor when the body reassigns the slice.
