type: Fixed

**Closure checks follow reachable loop exits.** A loop over a nonempty fixed array can prove that a later return is unreachable. A post statement that stops before its failure jump does not create an exit.
