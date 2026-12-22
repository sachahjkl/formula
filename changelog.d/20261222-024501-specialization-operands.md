type: Changed

**Reuse checks for complete generic procedures.** Perf can replay slice transfers, element returns and functions that read a count or return a slice from a structure. It checks field names and types against the current layout before replay.
