type: Fixed

**Switch case jump targets**: The checker rejects fallthrough outside a switch statement case or into a case with bindings, including jumps inside nested blocks. Type queries check jump targets in `#run` operands without executing them.
