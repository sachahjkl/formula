type: Fixed

**Local constants in expression probes**: `is_constant` can check a local constant whose value depends on `#run` without executing it. Invalid uses still report their own errors.
