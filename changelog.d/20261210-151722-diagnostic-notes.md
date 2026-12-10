type: Added

**The notes of a diagnostic in JSON and on a terminal**: `--format json` gives the `help:`, `note:` and `expected:` lines of a diagnostic as the arrays `help`, `note` and `expected`, each note with its message, the text that replaces the span when a help proposes a name, and the line of the declaration that it names. A terminal shows a name of a message in bold with no backticks, and the place of that declaration muted, `(declared at line 41)`.
