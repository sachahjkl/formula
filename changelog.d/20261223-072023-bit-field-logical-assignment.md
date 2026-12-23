type: Fixed

**Logical assignments to bit fields.** `&&=` and `||=` now compile for boolean members of a `bit_field`. They evaluate the target once and skip the right operand when the member already decides the result. Changes to neighbouring fields survive the assignment.
