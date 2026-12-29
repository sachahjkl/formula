type: Fixed

**Order of compile-time operands**: Comparisons and free operators evaluate explicit `#run` operands in written order when their types are known without evaluating the values. A symmetric operator keeps that order when it swaps parameter positions.
