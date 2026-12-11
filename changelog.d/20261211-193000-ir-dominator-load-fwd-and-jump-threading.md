type: Changed

**Added dominator load forwarding, `(a + b) - a` folding, and known-condition jump threading in `--release`.** Non-volatile loads now forward across alias-free paths from dominating blocks into merge blocks, integer `(a + b) - a` folds to `b`, and branch-only blocks whose comparison is already decided on an incoming edge thread directly to their targets (`knucleotide` −7.3% cycles, −13.0% instructions; `src/driver` release build −0.76% instructions).
