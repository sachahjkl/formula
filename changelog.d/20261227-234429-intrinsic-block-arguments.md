type: Fixed

**Local variables in intrinsic arguments**: Calls in a block passed to an intrinsic now read the correct locals during generic argument inference. This also fixes invalid calls through local procedure aliases.
