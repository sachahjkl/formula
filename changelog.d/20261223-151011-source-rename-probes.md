type: Fixed

**Renaming inside expression probes**: source edits update resolved names in `compiles` and `is_constant`, even when `compiles` returns false. The editor rejects a rename that binds a previously unresolved name in a probe.
