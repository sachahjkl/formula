type: Fixed

**Recursive calls with local pointers.** The checker now finishes when each call adds a local to a linked list.
It preserves captures reachable through earlier calls and distinguishes the current local from those earlier values.
