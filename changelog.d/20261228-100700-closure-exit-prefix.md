type: Fixed

**Order of compile-time calls during closure checks.** A clean return no longer prepares a helper only because another path crosses a loop, switch, conditional value or expansion.
