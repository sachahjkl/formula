type: Fixed

**Closure captures in column arrays**: The compiler rejects returned callbacks that capture the current procedure's locals through fixed `#soa` arrays or `#aosoa` tiles.
