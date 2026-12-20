type: Fixed

**Returning callbacks from loops**: E5051 now detects local captures that survive a conditional assignment or a copy in the post statement. A post statement that replaces the capture after a normal iteration or a `continue` no longer causes a false rejection.
