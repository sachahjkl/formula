type: Fixed

**Unused pattern bindings (E5210)**: The checker counts uses of the same binding in the guard and body, including in generated code, type annotations, probes and captures. A use of a shadowing declaration does not count.
