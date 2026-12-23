type: Fixed

**Procedure group arguments**: A polymorphic callback or lambda can take its type from another argument. When a direct call cannot infer a callback input type, the diagnostic points to the callback argument. An exact array member wins over a slice borrow in a procedure group, including for `#expand` members.
