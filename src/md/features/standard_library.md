# Formula Standard Library (`formula:*`)

## Purpose

The `formula:` collection (`library/`) gives Formula programs a self-contained, arena-oriented standard library that compiles with zero C library, zero garbage collector, and identical bytes across clang, chibicc, Linux, and Windows. It serves freestanding/Modus modules, hosted Linux and Windows tools, build programs, and the self-hosted Formula compiler from one codebase.

## Layered architecture

### Layer 1: Freestanding core (zero OS imports)

Every Layer 1 module depends only on `base:builtin`, `base:intrinsics`, and lower Layer 1 modules. Every procedure works inside pure `#run`, Linux executables, Windows PE32+ executables, UEFI applications, and Modus modules:

- **`formula:memory`** (`library/memory/`): fixed-buffer `Arena` allocator (`arena_make`, `arena_mark`, `arena_reset`, `arena_clear`, `arena_allocate`, `arena_allocate_bytes`, `arena_allocate_slice`, `arena_clone_bytes`, `arena_clone_string`), power-of-two alignment helpers (`align_forward`, `is_power_of_two`), and explicit byte slice primitives (`bytes_zero`, `bytes_fill`, `bytes_copy`, `bytes_equal`, `bytes_compare`).
- **`formula:hash`** (`library/hash/`): deterministic 64-bit FNV-1a (`fnv1a_64`, `fnv1a_64_string`), IEEE CRC32 (`crc32`), and pure-Formula BLAKE3 (`blake3`, `blake3_string`, `blake3_hex`) verified against the official BLAKE3 test vectors.
- **`formula:strings`** (`library/strings/`): FPU-free arena-backed `String_Builder`, decimal/signed/hex integer formatting, padding helpers (`builder_append_repeated`, `builder_append_padded_left`, `builder_append_padded_right`), integer parsing, prefix/suffix/index/contains/trim/split operations, UTF-8 rune decode/encode (`utf8_decode`, `utf8_encode`), and ASCII case helpers (`ascii_lower`, `ascii_upper`, `ascii_equal_fold`).
- **`formula:collections`** (`library/collections/`): polymorphic arena-backed `Dynamic_Array($Element)` (append, pop, reserve, slice, clear), polymorphic open-addressing `Hash_Map($Key, $Value)` with linear probing and power-of-two growth, and a string-keyed `String_Interner` returning stable `u32` identifiers for compilers and symbol tables.
- **`formula:sort`** (`library/sort/`): deterministic polymorphic sorting (`sort_slice` using bottom-up / in-place heapsort + insertion sort for $O(n \log n)$ worst-case time and zero recursion/heap allocations) and binary search (`binary_search`).
- **`formula:math`** (`library/math/`): integer/float clamping, min/max/abs, power-of-two rounding, bit counting (`leading_zeros`, `trailing_zeros`, `population_count`), fixed-angle / Taylor `sine` and `cosine`, `square_root`, and value types `Vector2`, `Vector3`, `Vector4`, and `Matrix4`.
- **`formula:output`** (`library/output/`): semantic CLI output adapter (`Output_Style`: `Plain`, `Heading`, `Accent`, `Command`, `Muted`, `Location`, `Error`, `Success`; `Output_Format`: `Plain`, `Ansi`, `Runs`) writing to a `strings.String_Builder` with integer/float formatting (`write_int`, `write_uint`, `write_float`, `append_float`) and optionally recording `(offset, length, style)` `Style_Run` spans for rich terminals and Modus panes.
- **`formula:path`** (`library/path/`): cross-platform POSIX `/` and Windows `\` path manipulation (`is_separator`, `is_absolute`, `base_name`, `parent`, `extension`, `stem`, `join`, `normalize`). Slicing helpers perform zero allocations; `join` and `normalize` allocate into an explicit `memory.Arena`.
- **`formula:time`** (`library/time/`): freestanding nanosecond `Duration` arithmetic and unit conversions (`NANOSECOND`, `MICROSECOND`, `MILLISECOND`, `SECOND`, `MINUTE`, `HOUR`, `from_*`, `to_*`, `to_milliseconds_f64`, `to_seconds_f64`, `elapsed`, `duration_add`, `duration_subtract`).
- **`formula:testing`** (`library/testing/`): freestanding unit test harness (`T`, `expect`, `expect_value`, `fail`, `fail_now`, `failed`) matching Modus `testing` assertions with zero heap allocations.
- **`formula:canvas`** (`library/canvas/`): freestanding 32-bit BGRA pixel framebuffer (`Surface`, `Color`, `Rect`), filled/stroked geometry, alpha blending, and embedded 8x8 bitmap font rendering shared across Linux X11 and Windows GDI.

### Layer 2: Executable & system formats

Pure-Formula binary emitters and wrappers driven from build programs (`formula build`) with zero external assembler or linker:

- **`formula:elf`** (`library/elf/`): direct x86-64 Linux ELF64 executable writer with `.symtab`/`.strtab` symbol tables.
- **`formula:elf_wrapper`** (`library/elf_wrapper/`): position-independent Linux ELF host wrapper around Modus `.module` images with RELR relocations and `formula:linux` syscall shims.
- **`formula:pe`** (`library/pe/`): Windows x86-64 PE32+ executable writer (`.idata` DLL imports, CUI/GUI subsystems, resources) and UEFI PE32+ application emitter.
- **`formula:module_image`** (`library/module_image/`): Modus `.module` image builder and metadata writer.

### Layer 3: Host OS

Thin, honest platform layers for hosted programs and opt-in `--impure` `#run` tooling:

- **`formula:os`** (`library/os/`): portable host procedures over `formula:linux` and `formula:windows` without leaking POSIX file descriptors, negative `errno`, or Win32 `HANDLE`/`DWORD` types:
  - `memory_allocate` / `memory_free`
  - `write_standard_output` / `write_standard_error`
  - `stream_is_terminal`
  - `monotonic_nanoseconds`
  - `read_entire_file` / `write_entire_file`
  - `exit_process`
  Dispatch selects `formula:windows` when `target.OS == .Windows` or when running under `--impure` `#run` on a Windows host (`compiler.HOST_OS == .Windows && target.OS == .Linux`); selects `formula:linux` on Linux; and compiles to clean failure stubs under `.Freestanding` or `.Modus` without pulling in Linux or Windows symbols. Pure builds never see host OS differences because `compiler.HOST_OS` is `.Unknown` unless `--impure` is passed.
- **`formula:linux`** (`library/linux/`): canonical x86-64 Linux syscall ABI bindings and constants used by `formula:os` and Linux executables.
- **`formula:windows`** (`library/windows/`): canonical Win32 x86-64 `kernel32.dll`, `user32.dll`, and `gdi32.dll` bindings used by `formula:os`, Windows PE32+ executables, and live GUI tools.

## Portable discovery

The `formula` binary locates `library/` automatically with zero configuration:

1. `$FORMULA_ROOT/library` when the `FORMULA_ROOT` environment variable is set.
2. `<exe_dir>/library` (portable Linux `.tar.gz` and Windows `.zip` release archives).
3. `<exe_dir>/../share/formula/library` (Nix store and FHS `bin/formula` installs).
4. `<exe_dir>/../library` and `<exe_dir>/../../library` (in-repository `build/clang/formula` builds).

## Naming and conventions

- Every Formula-authored procedure, type, field, and parameter uses complete English words (`descriptor`, `buffer`, `length`, `capacity`, `alignment`, `monotonic_nanoseconds`).
- Fallible operations return `(value, ok: bool)` (no exceptions, no global `errno`).
- Every allocation takes an explicit `^memory.Arena` (or OS virtual memory call in `formula:os`). No hidden global allocator exists.

## Refused forms

- **Hidden global heap allocator.** Keeping arenas explicit means Layer 1 works identically in `#run`, kernels, bootloaders, and CLI tools with zero runtime startup code.
- **POSIX / libc emulation.** `formula:os` exposes only whole-file, standard-stream, clock, virtual-memory, and exit primitives with explicit errors, keeping platform boundaries thin and honest.
