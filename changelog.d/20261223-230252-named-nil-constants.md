type: Fixed

**Named nil constants**: A module constant that holds `nil` takes its layout from each use. A use such as `len(EMPTY)` reports a type error during checking.
