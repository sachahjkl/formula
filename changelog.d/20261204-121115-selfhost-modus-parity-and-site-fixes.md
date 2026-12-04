type: Fixed

**Self-hosted compiler parity and reference site fixes**: the self-hosted compiler now flattens multi-hop aliases, accepts `"cdecl"`, `"system"`, and `"sysv"` calling conventions in procedure-type casts, and compiles Modus's `modustool` while preserving byte-for-byte `stage2 == stage3` and `stage3_release == stage4_release` fixed points. The static site generator also syntax-highlights fenced Formula blocks in documentation comments and uses a separate temporary arena so large module pages no longer lose their document header.
