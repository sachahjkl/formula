type: Fixed

**A local constant keeps its value after a scope that declares an alias, a `#bake_arguments` or a procedure literal**: the end of such a scope removed constants of the outer scope from the constants that an array length or `#assert` reads, so `[N]int` read the constant `N` of the module with no error, or gave "array length must be a non-negative constant integer".
