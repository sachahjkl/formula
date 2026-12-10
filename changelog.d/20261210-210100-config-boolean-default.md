type: Fixed

**`#config` with a boolean expression as its default is a boolean**: `#config(NAME, build_target.OS != .Modus)` gave an integer, so a `bool` variable refused it; only the literals `true` and `false` gave a boolean.
