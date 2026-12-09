type: Changed

**More code takes the optimising path in release mode, second round**: calls through procedure values in locals and globals, conversions between a type and its distinct types, `compare_exchange`, and `#secure` assignments now compile through the IR. In the compiler itself, the procedures on the older backend fall from 165 to 113 of 2,443; in the tests, from 18% to 10%.
