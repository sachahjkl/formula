type: Fixed

**A module constant converts a float to an integer**: `SEVEN :: int(7.0)` and `cast(i32)12.75` stopped the build with an internal error at their use. They now convert toward zero, as in a body and in `#run`.
