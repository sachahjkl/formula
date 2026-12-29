type: Fixed

**Closure captures at switch exits**: The compiler checks the captures present at each switch jump. A fallthrough carries captures to the next case, and a break carries them to the exit of its target.
