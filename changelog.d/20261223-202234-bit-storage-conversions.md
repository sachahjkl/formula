type: Fixed

**Bit set and bit field conversions**: A set with bit 63 set keeps its unsigned value when widened. A signed bit field now keeps its sign in a constant, in `#run` and at runtime.
