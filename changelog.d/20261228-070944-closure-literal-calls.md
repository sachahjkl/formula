type: Fixed

**Calls to known closures**: The checker now rejects local captures returned through a known closure. It accepts a callback after the closure replaces a local capture with a borrowed value.
