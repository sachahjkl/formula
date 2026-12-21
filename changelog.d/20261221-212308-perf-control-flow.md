type: Changed

**Reuse machine code for branches and loops in Perf.** Linux amd64 release builds now reuse eligible procedures with multiple blocks. The compiler checks the current instructions and control flow before reuse.
