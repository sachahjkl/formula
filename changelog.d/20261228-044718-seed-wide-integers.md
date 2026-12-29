type: Fixed

**The bootstrap preserves both words of 128-bit integers.** It checks the full value before an implicit conversion.
Integer division, shifts, comparisons, arguments and results keep their high word.
