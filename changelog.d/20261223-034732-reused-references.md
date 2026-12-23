type: Changed

**Measure reference reuse after a rename.** `formulatool bench-source` reports how many references still resolve to the same declarations, including shorthand fields. The incremental checker also reuses verified returns with multiple results and nested field reads.
