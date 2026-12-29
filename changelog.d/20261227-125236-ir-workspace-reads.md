type: Fixed

**IR rewrites with compile-time workspaces**: `formula test --write-ir` can update a file when its workspaces read independent inputs. Reads of the original file still prevent its replacement, even after a workspace resets.
