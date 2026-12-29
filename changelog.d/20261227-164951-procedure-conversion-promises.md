type: Fixed

**Callable conversions preserve non-returning promises.** A conversion cannot add a `-> !` promise that the source type does not provide, including in callback parameters and results. A cast to a plain procedure cannot discard a closure’s environment.
