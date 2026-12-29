type: Fixed

**Iterator groups check the final receiver type.** A group skips incompatible receivers after `#modify` and prefers an array match over a slice borrow. Named iterators evaluate a `#run` receiver once with the selected parameter type.
