type: Fixed

**`--release` no longer stops with SIGSEGV when the inliner gives up on a callee**: the inliner stops the lowering of a callee at its 512th value, and a form that went on after that stop read or wrote a table of the compiler 4 GiB too far, so a large callee with `or_return` on a boolean or a loop on a `#soa` array could crash the build. The modules `drawing` and `text_rendering` of modus build in `--release`.
