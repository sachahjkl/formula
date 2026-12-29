type: Fixed

**Expansion argument order and captures**: `#expand` evaluates explicit runtime arguments in written order, then omitted defaults in parameter order. A direct return of an argument preserves its closure captures, and checking `Code` does not change the caller's runtime capture state.
