type: Fixed

**Top-level declarations keep their scope across branches.** A declaration can use a name supplied later by an active `#if` or `#insert`. An `else` block keeps the declarations after its first nested condition.
