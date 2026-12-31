type: Fixed

**Unavailable constant values in native builds**: The checker uses a constant's known type to diagnose incompatible operands. If native code needs the value and it is unavailable, the compiler reports the constant at its use. A supplied argument leaves the default unevaluated.
