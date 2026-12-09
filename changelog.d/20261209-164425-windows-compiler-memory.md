type: Fixed

**The compiler on Windows no longer runs out of arena**: it committed its whole arena at start, so it took 512 MiB or 1 GiB at most and failed on large builds. It now reserves 4 GiB (2 GiB for each workspace) and commits as the compile grows, as on Linux.
