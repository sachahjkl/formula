type: Fixed

**`count_leading_zeros` of a negative signed integer is 0 at each width**: for x86-64 processors with no `lzcnt` (`--cpu baseline`, the default), it gave the count minus 64 plus the width, so -56 for an `i8` of -117, in debug and release; `#run` and `--cpu x86-64-v3` gave 0.
