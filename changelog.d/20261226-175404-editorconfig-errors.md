type: Fixed

**Incomplete EditorConfig settings**: Formula reports `E3223` if it cannot read the diagnostic settings or finish matching a pattern. It refuses to reuse a cached build or an editor action with unknown settings. `fmt -w` leaves the affected file unchanged.
