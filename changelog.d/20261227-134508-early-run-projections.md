type: Fixed

**Early compile-time calls in constant fields**: `#run` can read an independent field of a constant whose initializer is still in progress.
