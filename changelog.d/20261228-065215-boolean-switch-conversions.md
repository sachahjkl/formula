type: Fixed

**Boolean conversions in switches.** The checker now accepts a missing return in an unreachable arm when a boolean conversion preserves a known value.
This applies to procedures and failure handlers.
