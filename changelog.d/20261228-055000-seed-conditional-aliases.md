type: Fixed

**The seed follows file-private names in later conditions.** An earlier condition no longer fixes an alias to a module declaration. Nested conditions see all direct declarations in their branch. The seed rejects `#defined` instead of assuming the name is absent.
