type: Fixed

**Bootstrap conversions**: the seed truncates floating constants for integer and pointer conversions, preserves string addresses and clears complete nil aggregates. It rejects invalid constant conversions and unsupported scalar array fills before generating code.
