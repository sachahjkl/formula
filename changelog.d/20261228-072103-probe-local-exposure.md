type: Fixed

**Local references in expression probes**: Taking a local's address or capturing it by reference inside `compiles` or `is_constant` no longer causes false closure lifetime errors in the surrounding procedure.
