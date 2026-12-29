type: Fixed

**Borrowed callbacks in padded arrays**: After a copy from an array of padded records, an unknown index can select a borrowed callback without inheriting a sibling's local capture.
