type: Fixed

**Closure capture checks in integer ranges**: The compiler uses the first index in traversal order for `#reverse` ranges. It no longer relies on that value when code writes to the index or takes its address.
