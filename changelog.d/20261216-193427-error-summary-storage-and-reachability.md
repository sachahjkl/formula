type: Fixed

**Error summaries use stored enum values and reachable exits.** `formula explain` now recognizes enum aliases created by truncation, skips returns after a terminating statement, and distinguishes exit cleanup from cleanup that runs before a bare return. `formula diff --errors` includes incomplete error summaries in its overall coverage.
