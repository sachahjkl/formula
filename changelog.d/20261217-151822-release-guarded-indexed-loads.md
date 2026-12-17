type: Changed

**Faster guarded indexed loads**: Release builds can reuse the values read by a guarded index choice and move conditional integer additions onto the paths that need them.
