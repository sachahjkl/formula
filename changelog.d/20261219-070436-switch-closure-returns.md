type: Fixed

**Closure returns through a switch.** Formula rejects local captures returned through switch expressions or assigned in a case that reaches the return. A case that returns early no longer changes the callback seen by another case.
