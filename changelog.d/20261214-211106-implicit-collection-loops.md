type: Added

**Implicit collection loops**: `for table { use(it, it_index) }` evaluates the collection once. Each nested collection loop has its own value and index.
