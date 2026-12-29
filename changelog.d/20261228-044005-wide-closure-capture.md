type: Fixed

**Closures preserve 128-bit integers captured by value.** A closure could read unrelated data from its environment instead of the captured integer.
