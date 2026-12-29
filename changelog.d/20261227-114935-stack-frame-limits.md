type: Fixed

**Stack frame limits.** If local storage or a block of call arguments exceeds the range of its stack offsets, the compiler reports E7097. Large frames can no longer wrap around and overlap other values.
