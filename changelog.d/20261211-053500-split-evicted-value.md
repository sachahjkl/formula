type: Changed

**A release build keeps a value of an outer loop in a register around an inner loop that has no room for it**: such a value went to the stack for its whole life, and now goes there only across the inner loop. `bigint_mul` of the benchmarks runs 12% fewer instructions. A release build takes about 0.08% more instructions.
