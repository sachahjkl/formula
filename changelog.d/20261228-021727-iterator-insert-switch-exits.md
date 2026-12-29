type: Fixed

**Iterator targets in inserted bodies**: A `fallthrough` or `continue switch` inside an iterator loop body now targets the caller's switch case or `#threaded switch` and runs the deferred actions of every scope it leaves. Nested iterator expansions keep the same caller targets.
