type: Fixed

**`#run` reads a negative typed constant of 128 bits that fits 64 bits with its sign in its high word**, as native code does. Before, `N : i128 : -5` read as 2^64 − 5 in `#run`.
