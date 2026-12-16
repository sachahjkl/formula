type: Added

**Reuse callers in release builds**: The Linux amd64 procedure cache can reuse eligible callers of internal integer procedures marked `@(force_no_inline)`, even after the target body changes.
