type: Changed

**Faster scans in release builds.** A loop that stops at a delimiter or a bound can retest the bound once at the exit instead of saving a boolean on each iteration.
