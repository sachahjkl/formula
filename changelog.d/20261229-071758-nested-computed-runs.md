type: Fixed

**Nested runs in computed arrays**: An enclosing `#run` waits for reached nested runs, including call arguments in inline projections. A known condition skips the inactive arm, and a workspace retry reuses completed runs.
