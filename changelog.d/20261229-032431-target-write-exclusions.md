type: Fixed

**Dead writes before assignment targets**: A0002 reports dead writes when an earlier source or target prevents a later target from taking a local's address. A deferred read in a target also preserves warnings for values overwritten by a source.
