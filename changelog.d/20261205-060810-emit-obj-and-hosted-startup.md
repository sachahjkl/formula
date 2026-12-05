type: Added

**Native `--emit-obj` ELF64 object emission and hosted C-CRT startup**: `formula build --emit-obj <root> -o <out.o>` compiles Formula programs directly into Linux x86-64 `ET_REL` object files with O(N) symbol deduplication, `@(link_name)`/`@(link_prefix)` foreign `SHN_UNDEF` relocations, and a SysV C-ABI `main(argc, argv, envp)` wrapper that wires `posix.environ`, `os.args`, `context.allocator`, and runtime global initializers for direct linking with C and Rust libraries via `cc`.
