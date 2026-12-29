type: Fixed

**Boolean switch selection.** The checker now recognizes known results of `!`, `&&` and `||` in switch subjects and alternatives.
Unreachable arms no longer cause missing return or closure escape errors in these cases.
