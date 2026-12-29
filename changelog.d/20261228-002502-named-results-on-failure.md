type: Fixed

**Named results on failure.** When `or_return` propagates a failure, named results keep their initial values and any later writes through aliases. Grouped initializers apply to each named result, even after an unnamed result.
