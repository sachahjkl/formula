type: Fixed

**Type queries respect procedures named `type_of`.** Layout queries use the procedure's result type without calling it. A1002 again suggests `typeid_of(value)` for a redundant builtin query and leaves user procedures intact.
