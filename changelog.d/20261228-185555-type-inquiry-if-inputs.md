type: Fixed

**Inactive branches in a required run**: A type inquiry no longer evaluates a deferred local constant just because an inactive `if` branch refers to it. The compiler still checks both branches.
