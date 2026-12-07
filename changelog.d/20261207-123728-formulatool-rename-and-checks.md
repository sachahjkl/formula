type: Changed

**Project tool renamed to `formulatool` with automated invariant checks**: The project tool source and build binary now live at `tools/formulatool/` and `build/formulatool`, tool working memory uses `Growing_Arena`, and `formulatool check` enforces `Allocator` rules across `library/` alongside stale-name checks.
