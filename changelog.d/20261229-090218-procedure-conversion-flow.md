type: Fixed

**A conversion to a `-> !` type keeps the following code reachable.** The compiler now sees later reads and reports missing returns and escaping local captures on these paths.
