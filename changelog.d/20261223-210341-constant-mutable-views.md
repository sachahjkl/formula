type: Fixed

**Constant views reject reads of mutable arrays.** The compiler reports the variable at the original read. `raw_data` can still take the address of a fixed array element.
