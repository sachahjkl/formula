type: Fixed

**Closure checks before execution**: `compiles` and `#run` now account for calls that prevent a callback replacement. The checker reports each return that exposes a local capture.
