type: Fixed

**A procedure with the name of a builtin type is called**: `cstring :: proc(...)`, in a source module or in a procedure, made `cstring(x)` a conversion to `cstring`, also in `#run`, and stopped the lowering with an internal error when the call had two arguments.
