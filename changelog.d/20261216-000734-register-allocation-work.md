type: Changed

**Less work in register allocation.** The compiler reuses the control-flow order when it can and skips stack-slot analysis in procedures without stack slots.
