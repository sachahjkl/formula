type: Fixed

**Local captures in union bindings.** The checker rejects a returned callback that captures local variables when a switch selects it from a union. This also applies to deferred switches.
