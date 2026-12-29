type: Fixed

**Type queries preserve local array types.** A query can inspect a computed array without executing a deferred `#run` in an element. It still reports invalid element types and missing names.
