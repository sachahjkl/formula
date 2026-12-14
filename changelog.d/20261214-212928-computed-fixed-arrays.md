type: Added

**Compute fixed arrays from a range.** `int.[for i in 0..<16 yield i*i]` builds a `[16]int`. The bounds must be constant. The body can use runtime values and runs once per element in order.
