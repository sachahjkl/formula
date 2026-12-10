type: Changed

**The build cache no longer reads the compiler at each build**: the compiler hashes its executable once and keeps the identity in the cache folder, under the file status of the executable, so a replaced compiler still misses. A program with `#run`, which is never stored, does no cache work. A warm hit of a small program costs 0.2 M instructions instead of 12 M.
