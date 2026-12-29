type: Fixed

**Captures in generic calls.** When a generic call returns a parameter, it keeps the captures present when the caller supplied that argument. Later arguments, deferred writes and failed probes cannot change the saved closure.
