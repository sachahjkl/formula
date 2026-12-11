type: Changed

**A long chain of `else if` builds in release in time in proportion to it**: 30,000 levels build in 0.15 s, where they took more than two minutes, as the threading of join blocks and the value numbering no longer walk the procedure or the chain of dominators for each block. A release build of the compiler itself runs 6.2% fewer instructions.
