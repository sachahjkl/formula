type: Fixed

**Local procedures in type queries use less memory.** When several compile-time calls determine one type, the checker keeps one signature per local declaration across calls.
