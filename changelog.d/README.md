# changelog.d

This folder holds one fragment for each change that a user can see and that no release holds yet. `CHANGELOG.md` holds the releases. Two branches never change the same lines of `CHANGELOG.md`, because they add fragments only.

## The format

A fragment is `changelog.d/<yyyymmdd-hhmmss>-<subject>.md`. The time is the time of the host when the fragment was written. The subject has only the lowercase letters a to z, the digits and `-`, at most 48 bytes.

```
type: Added

**The thing**: what the compiler does now, for a user, in one or two sentences.
```

- Line 1 is `type: <type>`. The type is one of `Added`, `Changed`, `Deprecated`, `Removed`, `Fixed` or `Security`.
- Line 2 is empty.
- The text is one entry: one paragraph, with no empty line, no heading and no list.
- Start the entry with a short bold summary. Then say what changed for the user, not how the code changed. Give a measured number when it matters, with its condition.

## The release

A release moves the fragments into a new section of `CHANGELOG.md`, with the version and the date, then deletes them. The project tool does this and checks the format of each fragment. Until the tool exists, the format is checked by a reader (`ROADMAP.md`).
