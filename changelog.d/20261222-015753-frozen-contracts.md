type: Changed

**Reduce contract checks in Perf.** Frozen executable reports use the same contract roots as the command line. The checker reuses call sites in unchanged files and resolves their targets again.
