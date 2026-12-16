type: Changed

**Lower peak memory during parallel builds**: merging generated code uses less memory. Building the compiler with 16 threads and no cache used 8% less peak memory in debug and 9% less in release.
