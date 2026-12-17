type: Fixed

**Correct branch results in release builds**: The compiler checks the current control flow before it removes a repeated branch. A redirect can no longer make it skip a branch on a new path.
