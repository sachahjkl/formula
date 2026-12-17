type: Changed

**Faster counted loops under register pressure**: Release builds can move the loop test after the body when unrolling exceeds its limits. On the Xeon E-2388G, this reduced user cycles by 5.59% in the register-pressure benchmark.
