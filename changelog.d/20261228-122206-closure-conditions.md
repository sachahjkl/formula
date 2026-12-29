type: Fixed

**Repeated Boolean tests preserve closure lifetimes.** The checker now accepts safe returns when the same stable condition selects a deferred write and the returned callback.
