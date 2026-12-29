type: Fixed

**Conditional expressions in `#modify`.** The compiler now evaluates only the selected arm of a `#if` expression in a modifier or its nested `#run`. A discarded call no longer prevents the modifier from running.
