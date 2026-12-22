type: Fixed

**Keep the width of typed integer constants.** `~u8(3)` now gives 252 during checking. The bounds of `i128` keep both words in comparisons and specializations.
