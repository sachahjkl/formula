type: Fixed

**Tests of `#no_nil` unions**: Assertions and type switches select the only variant even when the union stores no tag. Patterns test and bind the payload of the first variant.
