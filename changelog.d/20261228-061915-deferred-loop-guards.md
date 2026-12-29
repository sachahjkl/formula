type: Fixed

**Closure checks in deferred loops.** The checker now tracks callbacks across breaks and continues in deferred loops. It rejects escaping captures on a continue from a switch test or guard and accepts a break that excludes the capture.
