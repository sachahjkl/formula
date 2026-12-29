type: Fixed

**Array captures across loop iterations.** The compiler follows captures from an earlier iteration through array reads, copies, known aliases and deferred assignments. A definite overwrite clears only the selected positions.
