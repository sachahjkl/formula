type: Fixed

**Vector initializers and branches.** Scalar initializers fill every lane, and a branch that cannot reach the result no longer supplies a spurious vector value. Compile-time vector minimum and maximum select the second operand on ties and NaN.
