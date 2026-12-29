type: Fixed

**Constant ordering comparisons**: Compile-time comparisons use the bound ordering builtin and check its arguments against a concrete peer on either side. An explicit floating-point conversion uses the completed result, including when the builtin has an alias.
