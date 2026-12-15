type: Changed

**Faster builds of large programs**: The compiler finds which procedures to emit in parallel when enough bodies are ready. On the compiler's own sources at 16 threads, this phase takes about 7 ms less in debug builds.
