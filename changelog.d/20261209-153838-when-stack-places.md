type: Fixed

**A local read in a `#if` block keeps its stack place**: the old backend could give the place of such a local to a later local of 64 bytes or more, so the read in the block saw the other local.
