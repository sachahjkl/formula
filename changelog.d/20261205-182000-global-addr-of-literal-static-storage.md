type: Fixed

**Static storage for global address-of-literal initializers**: Taking the address of a compound literal or other non-lvalue in a package-level global, `@(static)` local, or `#add_context` default initializer now allocates distinct static `.data`/`.bss` storage instead of temporary stack slots in `__formula_main`, preventing subsequent global initializers and calls from clobbering the pointed-to values.
