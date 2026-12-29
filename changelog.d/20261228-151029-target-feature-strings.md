type: Fixed

**Target feature queries**: `intrinsics.has_target_feature` reads the correct procedure name and computed array element. It rejects runtime inputs even in skipped operands. A discarded branch or an empty constant array no longer starts a `#run` to obtain a feature name.
