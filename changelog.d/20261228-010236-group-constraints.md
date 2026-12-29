type: Fixed

**Check the first eligible group member before taking a later one.** Calls, expansions and procedure values now use the signature that `#modify` and `where` select, even when a constraint needs `#run`. A rejected member cannot change a retained global, consume a workspace handle or write an output.
