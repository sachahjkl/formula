type: Fixed

**Constant view queries**: The compiler folds lengths, element reads, and string joins on immediate constant views. Array dimensions can use the length of a view returned by `#run`, including a projected field. Fixed lengths use the operand's type without evaluating its elements or index.
