type: Added

**Pointers to external variables in object files**: Initialize writable globals and context defaults with addresses of external variables, fields and array elements.
This includes slices of external arrays and pointers from `raw_data`.
The linker resolves these addresses before the first call. Windows DLL imports still require startup code.
