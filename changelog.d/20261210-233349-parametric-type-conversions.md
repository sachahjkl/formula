type: Fixed

**A conversion to an instance of a parametric type builds**: `Maybe(int)(5)` and `Option(int)(5)` gave "`Maybe` is not declared" in a body and in `#run`, and a constant `M :: Maybe(int)(5)` of the file had no type and no error, so `v, ok := M.?` declared no name ("`ok` is not declared").
