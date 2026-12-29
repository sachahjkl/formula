type: Fixed

**Closure returns through indirect calls**: The checker rejects a return of a local capture through a known call target even when another target or an unknown alias is possible.
