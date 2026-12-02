# Formula Standard Library (`formula:*`)

## Purpose

The `formula:` collection (`library/`) gives Formula programs a self-contained, arena-oriented standard library that compiles with zero C library, zero garbage collector, and identical bytes across clang, chibicc, Linux, and Windows. It serves three users from one codebase: freestanding/Modus modules, hosted Linux and Windows tools, and the upcoming self-hosted Formula compiler.

## Layered architecture

### Layer 1: Freestanding core (zero OS imports)

Every Layer 1 module depends only on `base:builtin`, `base:intrinsics`, and lower Layer 1 modules. Every procedure works inside pure `#run`, Linux executables, Windows PE32+ executables, UEFI applications, and Modus modules:

- **`formula:memory`** (`library/memory/`): fixed-buffer `Arena` allocator (`arena_make`, `arena_mark`, `arena_reset`, `arena_clear`, `arena_allocate`, `arena_allocate_bytes`, `arena_allocate_slice`, `arena_clone_bytes`, `arena_clone_string`), power-of-two alignment helpers (`align_forward`, `is_power_of_two`), and explicit byte slice primitives (`bytes_zero`, `bytes_fill`, `bytes_copy`, `bytes_equal`, `bytes_compare`).
- **`formula:hash`** (`library/hash/`): deterministic 64-bit FNV-1a (`fnv1a_64`, `fnv1a_64_string`), IEEE CRC32 (`crc32`), and pure-Formula BLAKE3 (`blake3`, `blake3_string`, `blake3_hex`) verified against the official BLAKE3 test vectors.
- **`formula:strings`** (`library/strings/`): arena-backed `String_Builder`, decimal/signed/hex integer formatting and parsing, prefix/suffix/index/contains/trim/split operations, UTF-8 rune decode/encode (`utf8_decode`, `utf8_encode`), and ASCII case helpers (`ascii_lower`, `ascii_upper`, `ascii_equal_fold`).
- **`formula:collections`** (`library/collections/`): polymorphic arena-backed `Dynamic_Array($Element)` (append, pop, reserve, slice, clear), polymorphic open-addressing `Hash_Map($Key, $Value)` with linear probing and power-of-two growth, and a string-keyed `String_Interner` returning stable `u32` identifiers for compilers and symbol tables.
- **`formula:sort`** (`library/sort/`): deterministic polymorphic sorting (`sort_slice` using bottom-up / in-place heapsort + insertion sort for $O(n \log n)$ worst-case time and zero recursion/heap allocations) and binary search (`binary_search`).
- **`formula:math`** (`library/math/`): integer/float clamping, min/max/abs, power-of-two rounding, bit counting (`leading_zeros`, `trailing_zeros`, `population_count`), fixed-angle / Taylor `sine` and `cosine`, `square_root`, and value types `Vector2`, `Vector3`, `Vector4`, and `Matrix4`.
- **`formula:output`** (`library/output/`): semantic CLI output adapter (`Output_Style`: `Plain`, `Heading`, `Accent`, `Command`, `Muted`, `Location`, `Error`, `Success`; `Output_Format`: `Plain`, `Ansi`, `Runs`) writing to a `strings.String_Builder` and optionally recording `(offset, length, style)` `Style_Run` spans for rich terminals and Modus panes.

### Layer 2: Portable host OS layer (`formula:os`)

`library/os/` exposes complete-word, host-portable procedures over `formula:linux` and `formula:windows` without leaking POSIX file descriptors, negative `errno`, or Win32 `HANDLE`/`DWORD` types:

- `memory_allocate` / `memory_free`
- `write_standard_output` / `write_standard_error`
- `stream_is_terminal`
- `monotonic_nanoseconds`
- `read_entire_file` / `write_entire_file`
- `exit_process`

Dispatch selects `formula:windows` when `target.OS == .Windows` or when running under `--impure` `#run` on a Windows host (`compiler.HOST_OS == .Windows && target.OS == .Linux`); selects `formula:linux` on Linux; and compiles to clean failure stubs under `.Freestanding` or `.Modus` without pulling in Linux or Windows symbols. Pure builds never see host OS differences because `compiler.HOST_OS` is `.Unknown` unless `--impure` is passed.

## Naming and conventions

- Every Formula-authored procedure, type, field, and parameter uses complete English words (`descriptor`, `buffer`, `length`, `capacity`, `alignment`, `monotonic_nanoseconds`).
- Fallible operations return `(value, ok: bool)` (no exceptions, no global `errno`).
- Every allocation takes an explicit `^memory.Arena` (or OS virtual memory call in `formula:os`). No hidden global allocator exists.

## Refused forms

- **Hidden global heap allocator.** Keeping arenas explicit means Layer 1 works identically in `#run`, kernels, bootloaders, and CLI tools with zero runtime startup code.
- **POSIX / libc emulation.** `formula:os` exposes only whole-file, standard-stream, clock, virtual-memory, and exit primitives with explicit errors, keeping platform boundaries thin and honest.
