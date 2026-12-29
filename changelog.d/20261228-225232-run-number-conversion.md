type: Fixed

**Late numeric conversions after `#run`**: If an operator supplies a type after execution, the compiler now rejects calculations that can change value. Give the calculation inside `#run` an explicit type to select its precision.
