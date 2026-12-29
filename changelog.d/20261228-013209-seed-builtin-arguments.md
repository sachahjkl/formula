type: Fixed

**The bootstrap seed checks arguments to `len`, `panic` and `intrinsics.trap`.** It rejects unsupported operands and incorrect argument counts.
It evaluates the message before `panic` stops the program.
