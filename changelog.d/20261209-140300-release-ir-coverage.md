type: Changed

**More code takes the optimising path in release mode**: system calls, atomic operations, `pause`, `mfence`, `rdtsc`, `context`, default and named arguments, constants through a type such as `module.Enum.Member`, and `return f()` of a multi-value call now compile through the IR. In the compiler itself, the procedures on the older backend fall from 387 to 165 of 2,430.
