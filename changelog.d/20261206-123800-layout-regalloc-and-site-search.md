type: Fixed

**Recursive polymorphic layouts, reordered call arguments, and website search.** Defer polymorphic struct and union layout behind pointers and slices so mutually recursive types like `json.Value` and `collections.Map(string, json.Value)` never cache zero-sized layouts; extend live ranges across nested calls inside reordered named and variadic call arguments; and index all public library symbols in the website `search-index.json`.
