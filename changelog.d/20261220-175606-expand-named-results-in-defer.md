type: Fixed

**Named results in expansion defers**: Inner defers in `#expand` procedures can read the values set by `return` or `or_return`. Changes to named results during cleanup do not change the returned values or whether error cleanup runs.
