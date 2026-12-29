type: Fixed

**Report independent closure escapes.** An unreachable case or a type error in a switch test, guard or `#expand` branch no longer hides a closure escape on another path.
