type: Fixed

**Returning local callbacks**: E5051 now follows a callback through a field selected from a struct literal, an immediate address and dereference, or a direct call that simply returns its sole argument.
