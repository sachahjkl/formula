type: Fixed

**Single evaluation of `for-in` array iterables**: `for-in` and `for-zip` loops over fixed-size arrays now evaluate the iterable once before the loop. `std:testing.cleanup` raises its capacity to 256 and records a failure on overflow.
