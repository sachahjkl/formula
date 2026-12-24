type: Fixed

**Constant conditions compare the correct enum members.** When two enums share a member name, the result type no longer changes the comparison. For example, a build can select the Windows workspace system with `target.OS == .Windows`.
