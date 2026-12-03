type: Changed

**Pure-Formula `tools/module_run`**: replaced `tools/module_run/main.odin` with pure Formula (`tools/module_run/main.fm` and `tools/module_run/build.fm`) implementing Modus v9 validation, `formula:linux` memory mapping, RELR rebasing, `formula:crypto` BLAKE3 own-hash writing, record stream index writes, and W^X protection, built and verified byte-identically across clang and chibicc with zero Odin or `MODUS_SOURCE` dependency.
