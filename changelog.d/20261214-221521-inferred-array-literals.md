type: Removed

**Inferred array literals now use `T.[...]` only.** Replace `[?]int{1, 2}` with `int.[1, 2]`. Run `formula migrate <root>` to preview edits.
