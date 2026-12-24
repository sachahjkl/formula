type: Fixed

**Keep strings returned by `#run` valid.** Later compile-time calls and assertions no longer overwrite the bytes of a string constant. Views keep their original offset, even when empty. If the compiler cannot store a string, it reports E5004 once and leaves the result unpublished.
