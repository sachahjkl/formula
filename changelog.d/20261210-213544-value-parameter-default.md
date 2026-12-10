type: Fixed

**A default value for a `$` parameter is an error at the default**: `proc($N: int = 3)` or `proc($T: typeid = int)` passed its declaration, and each call that left the argument out gave "cannot infer polymorphic type parameter" at the call. A `$` parameter takes no default, as in Odin: the declaration gives "the value parameter `N` takes no default value" (or "the type parameter `T`") at its default, once, with `help: remove the default, and give `N` at each call`, and the calls add no error.
