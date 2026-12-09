type: Changed

**Release code and compile time**: on the 32 Formula benchmarks the release code takes 1.0% fewer cycles (geometric mean), up to 9.7% fewer on `knucleotide`, as byte accesses through a merged pointer now use one addressing instruction. A release build of the compiler takes 8% longer on 16 threads and 4% longer on one thread, as it optimises about 270 more procedures; debug builds are 7% to 9% faster.
