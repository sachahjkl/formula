type: Fixed

**A variable that `#run` gives has the type of its value**: `WEIGHTS := #run weights_make()` of an array or a record took the type `int`, so `WEIGHTS[0]` gave `cannot index a value of the type int`.
