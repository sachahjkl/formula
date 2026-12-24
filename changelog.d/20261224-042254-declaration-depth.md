type: Fixed

**Report deeply nested declaration blocks.** The compiler reports E3311 when declaration blocks exceed 256 levels, including `else #if` chains. It also rejects older snapshots that exceed this limit before checking them.
