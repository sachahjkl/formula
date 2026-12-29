type: Fixed

**Switch coverage**: A switch accounts for `nil` and unnamed enumeration values when checking where a closure can escape. An unguarded catchall handles these values. A guarded case does not prove that the switch handles a value.
