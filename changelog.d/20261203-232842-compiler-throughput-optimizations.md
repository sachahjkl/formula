type: Changed

**Faster compilation throughput**: compiling the 1,000,000-line benchmark corpus reaches 7.02M lines per second in default multi-threaded debug mode (up from 3.86M, 1.82x faster) and 6.69M lines per second with `--release` (up from 3.18M, 2.11x faster), while single-threaded throughput rises from 1.60M to 2.84M lines per second in debug mode (1.77x) and from 0.94M to 2.42M lines per second with `--release` (2.58x) with byte-identical machine code output.
