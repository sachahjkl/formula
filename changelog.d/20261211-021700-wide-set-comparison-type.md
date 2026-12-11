type: Fixed

**A comparison of a set of 16 bytes with a variable is a boolean wherever the checker folds it.** In the divisor of `/` or `%`, which the checker reads for a division by zero, `(S{1} == s) || x` was refused with "`||` takes a boolean, not `bit_set[int]`".
