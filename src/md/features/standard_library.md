# Formula Standard Library (`formula:*`)

## Purpose

The `formula:` collection (`library/`) gives Formula programs a self-contained, deeply data-oriented, arena-first standard library that compiles with zero C library, zero garbage collector, zero global mutable state, and byte-identical output across clang, chibicc, Linux, and Windows. It serves freestanding/Modus modules, hosted Linux and Windows tools, build programs, and the self-hosted Formula compiler from one codebase.

## Design principles

1. **Zero-is-initialization (ZII):** the zero value of every struct, handle, duration, interval, generator, cursor, and pool is valid or unambiguously empty/invalid.
2. **Explicit memory ownership:** every allocation takes an explicit `^memory.Arena` (or OS virtual memory call in `formula:os`). Caller-buffer and zero-allocation slice paths come first whenever the output bound is known.
3. **Zero global mutable state:** random generators, string interners, handle pools, and binary cursors live in explicit caller-owned values, keeping `#run` deterministic and multi-threaded code contention-free.
4. **Non-conflatable domain types:** angles use `math.Turns` instead of raw floats; time separates `Duration`, `Monotonic_Instant`, `Instant`, `Plain_Date`, `Plain_Time`, `Plain_Date_Time`, `Utc_Offset`, and `Offset_Date_Time`; colors separate `Srgb8`, `Linear_Rgb`, `Oklab`, and `Oklch`; binary cursors require explicit endianness (`_le` / `_be`).
5. **One mechanism per concept:** pre-1.0, obsolete shims are deleted rather than kept alongside better designs (`formula:temporal` replaces `formula:time`; turns-first trig replaces radians-first trig in `formula:math`).

## Layered architecture

### Layer 1: Freestanding core (zero OS imports)

Every Layer 1 module depends only on `base:builtin`, `base:intrinsics`, and lower Layer 1 modules. Every procedure works inside pure `#run`, Linux executables, Windows PE32+ executables, UEFI applications, and Modus modules:

- **`formula:memory`** (`library/memory/`): fixed-buffer `Arena` allocator (`arena_make`, `arena_mark`, `arena_reset`, `arena_clear`, `arena_allocate`, `arena_allocate_bytes`, `arena_allocate_bytes_uninitialized`, `arena_allocate_slice`, `arena_allocate_slice_uninitialized`, `arena_clone_bytes`, `arena_clone_string`), power-of-two alignment helpers (`align_forward`, `is_power_of_two`), and 64-bit word-unrolled byte slice primitives (`bytes_zero`, `bytes_fill`, `bytes_copy`, `bytes_equal`, `bytes_compare`).
- **`formula:hash`** (`library/hash/`): deterministic 64-bit FNV-1a (`fnv1a_64`, `fnv1a_64_string`), IEEE CRC32 (`crc32`), and pure-Formula BLAKE3 (`blake3`, `blake3_string`, `blake3_hex`) verified against the official BLAKE3 test vectors.
- **`formula:strings`** (`library/strings/`): FPU-free arena-backed `String_Builder`, decimal/signed/hex integer formatting, padding helpers (`builder_append_repeated`, `builder_append_padded_left`, `builder_append_padded_right`), integer parsing, prefix/suffix/index/contains/trim/split operations, UTF-8 rune decode/encode (`utf8_decode`, `utf8_encode`), and ASCII case helpers (`ascii_lower`, `ascii_upper`, `ascii_equal_fold`).
- **`formula:collections`** (`library/collections/`): polymorphic arena-backed `Dynamic_Array($Element)` (append, pop, reserve, slice, clear), polymorphic open-addressing `Hash_Map($Key, $Value)` with linear probing and power-of-two growth, string-keyed `String_Interner` returning stable `u32` identifiers, power-of-two circular `Ring_Buffer($Element)`, and word-at-a-time `Bit_Array`.
- **`formula:sort`** (`library/sort/`): deterministic polymorphic sorting (`sort_slice` using bottom-up / in-place heapsort + insertion sort for $O(n \log n)$ worst-case time and zero recursion/heap allocations) and binary search (`binary_search`).
- **`formula:math`** (`library/math/`): turns-first trigonometry (`Turns :: distinct f64`, exact quarter-turn range reduction where cardinal angles produce exact `0.0`, `1.0`, and `-1.0`; `sine`, `cosine`, `sine_cosine`, `tangent`, `arc_tangent_2`, `wrap_turns`, `shortest_turn_delta`, `lerp_turns`, and explicit radian/degree boundary adapters), scalar interpolation (`lerp`, `remap`, `smooth_step`, `smoother_step`), bit counting (`leading_zeros`, `trailing_zeros`, `population_count`, `next_power_of_two`), geometric algebra rotors (`Rotor2`, `Rotor3`), column-major `Matrix4` (turns-based rotations, perspective, look-at, transpose), vectors (`Vector2`, `Vector3`, `Vector4`), and axis-aligned bounding boxes (`Aabb2`, `Aabb3`).
- **`formula:temporal`** (`library/temporal/`): Temporal-grade, zero-allocation, ZII time and civil calendar arithmetic replacing `formula:time`: signed nanosecond `Duration`, strictly monotonic `Monotonic_Instant`, 128-bit Unix-epoch `Instant`, proleptic Gregorian `Plain_Date` (Howard Hinnant $O(1)$ civil/epoch-day conversion, ISO 8601 `Weekday` and `Iso_Week`, `Overflow_Policy` `.Reject`/`.Constrain` month/year arithmetic), `Plain_Time`, `Plain_Date_Time`, validated `Utc_Offset`, `Offset_Date_Time`, half-open `Date_Interval` and `Instant_Interval`, and zero-allocation / builder-backed RFC 3339 and ISO 8601 parsing and formatting.
- **`formula:handles`** (`library/handles/`): ZII generational `Handle` (`index`, `generation`; zero value is invalid) and polymorphic dense-packed `Pool($Element)` backed by an explicit `memory.Arena` with $O(1)$ insert, swap-remove, ABA-safe lookup, generation wrap protection (never wrapping to zero), and contiguous `pool_values` slice iteration.
- **`formula:random`** (`library/random/`): explicit-state deterministic PRNGs (`Splitmix64` seed expander and `Xoshiro256_Plus_Plus` `Generator`), Lemire's unbiased multiply-high bounded integer sampling (`next_bounded_u64`, `next_range_i64`), exact 53-bit unit floats (`next_unit_f64`), Fisher-Yates `shuffle_slice`, and RFC 9562 UUIDv7 generation and formatting (`uuid_v7_bytes`, `uuid_format`).
- **`formula:color`** (`library/color/`): non-conflatable perceptual color spaces (`Srgb8`, `Linear_Rgb`, `Oklab`, and turns-hue `Oklch`), exact IEC 61966-2-1 sRGB transfer functions, Bjorn Ottosson's OKLab/OKLCH transforms with Newton-Raphson cube root, linear-light alpha `over` compositing, perceptual `lerp_oklab` and shortest-turn `lerp_oklch`, and WCAG relative luminance and contrast ratio.
- **`formula:bytes`** (`library/bytes/`): zero-copy, bounds-checked, explicit-endian binary cursors (`Byte_Reader`, `Byte_Writer` with `u8`/`u16`/`u32`/`u64` little/big endian, byte slices, and unsigned LEB128 / signed zigzag varints) plus strict canonical RFC 4648 hexadecimal, Base64, and Base64URL encoders and decoders over caller buffers or an explicit `memory.Arena`.
- **`formula:output`** (`library/output/`): semantic CLI output adapter (`Output_Style`: `Plain`, `Heading`, `Accent`, `Command`, `Muted`, `Location`, `Error`, `Success`; `Output_Format`: `Plain`, `Ansi`, `Runs`) writing to a `strings.String_Builder` with integer/float formatting (`write_int`, `write_uint`, `write_float`, `append_float`) and optionally recording `(offset, length, style)` `Style_Run` spans for rich terminals and Modus panes.
- **`formula:path`** (`library/path/`): cross-platform POSIX `/` and Windows `\` path manipulation (`is_separator`, `is_absolute`, `base_name`, `parent`, `extension`, `stem`, `join`, `normalize`). Slicing helpers perform zero allocations; `join` and `normalize` allocate into an explicit `memory.Arena`.
- **`formula:testing`** (`library/testing/`): freestanding unit test harness (`T`, `expect`, `expect_value`, `fail`, `fail_now`, `failed`) matching Modus `testing` assertions with zero heap allocations.
- **`formula:canvas`** (`library/canvas/`): freestanding 32-bit BGRA pixel framebuffer (`Surface`, `Color`, `Rect`), filled/stroked geometry, alpha blending, and embedded 8x8 bitmap font rendering shared across Linux X11 and Windows GDI.
- **`formula:simd`** (`library/simd/`): portable `#simd` lane utilities built on `base:intrinsics` for 16-byte (`Vector_U8_16`), 4-lane (`u32`, `i32`, `f32`), and 2-lane (`u64`, `f64`) vectors: `splat`, unaligned loads/stores, bitmask extraction (`mask_u8`, `equal_mask_u8`), SIMD byte search (`first_matching_byte`, `find_byte`, `find_any_byte_2`, `find_any_byte_4`), horizontal reductions (`sum`, `min`, `max`, `any_true`, `all_true`), branchless `clamp` and `select_lanes`, and scalar/vector byte-swap helpers.
- **`formula:utf8`** (`library/utf8/`): SWAR (64-bit word) and `#simd[16]u8` accelerated RFC 3629 UTF-8 validation (`is_valid`, `validate_prefix`), ASCII fast paths (`is_ascii`, `count_ascii_prefix`), rune counting (`rune_count`, `count_non_continuation_bytes`), rune codec (`decode_rune`, `decode_last_rune`, `encode_rune`, `encode_rune_into`, `rune_width`, `REPLACEMENT_RUNE`), and double-ended `Rune_Iterator`.
- **`formula:io`** (`library/io/`): concrete, zero-virtual-dispatch, caller-buffer pull/push byte stream adapters (`Slice_Reader`, `Slice_Writer`, `Counting_Writer`, circular `Fixed_Pipe`, static-dispatch `Buffered_Reader($Source)` and `Buffered_Writer($Sink)`), explicit `Read_Result` / `Write_Result` / `Io_Status`, and `read_exact` / `write_all` / `copy_buffer` helpers.
- **`formula:json`** (`library/json/`): zero-copy RFC 8259 streaming `Scanner` (`Token`, `Token_Kind`, `Parse_Error` with byte offset and 1-based line/column), strict UTF-8 validation via `formula:utf8`, `\uXXXX` and UTF-16 surrogate pair unescaping (`unescape_string_into`, `unescape_string`), flat `Tape` builder and $O(1)$-skippable `Value_Index` navigation, and zero-hidden-allocation streaming `Writer` targeting `strings.String_Builder` or `io.Slice_Writer` with canonical escaping and optional pretty indentation.
- **`formula:compress`** (`library/compress/`): pure-Formula XXHash32 (`xxhash32`), LZ4 block codec (`lz4_compress_bound`, `lz4_compress_block_with_table`, `lz4_compress_block`, `lz4_decompress_block` with fast match copy and strict bounds checking against hostile or truncated inputs), and standard LZ4 Frame Format (`0x184D2204`, `lz4_frame_compress`, `lz4_frame_decompress`, `lz4_frame_decompress_arena`, `lz4_frame_content_size`).
- **`formula:command_line`** (`library/command_line/`): zero-allocation declarative flag and subcommand parser over `[]string` (`Flag_Spec` for `Bool`, `Int`, `Uint`, `String`, `Count`; `Command_Spec`; short `-v`, `-abc`, `-n4` and long `--out=path`, `--out path`, `--no-flag`, `--` terminator forms; closed `Outcome_Kind` and `Parse_Outcome`), plus help-text formatters targeting `strings.String_Builder` and `formula:output`.
- **`formula:crypto`** (`library/crypto/`): freestanding, zero-allocation cryptographic primitives with `#secure` non-elidable secret zeroing (`wipe`, `wipe_value`), branchless constant-time helpers (`constant_time_equal`, `constant_time_select_u8`, `constant_time_select_u64`), NIST FIPS 180-4 SHA-256 and SHA-512 (`Sha256_State`, `Sha512_State`), RFC 4231 HMAC-SHA256 (`hmac_sha256`, `Hmac_Sha256_State`), RFC 5869 HKDF-SHA256 (`hkdf_sha256_extract`, `hkdf_sha256_expand`), BLAKE3 (`Blake3_Hasher`, `blake3_hash`, `blake3_keyed_hash`, `blake3_derive_key`, `blake3_final_xof`), constant-time RFC 7748 X25519 (`x25519`, `x25519_public_key`), NIST SP 800-38D AES-128-GCM (`aes128_expand_key`, `aes128_encrypt_block`, `aes128_gcm_seal`, `aes128_gcm_open`), RFC 8032 Ed25519 (`ed25519_public_key`, `ed25519_sign`, `ed25519_verify`), and RFC 8439 ChaCha20-Poly1305 AEAD (`chacha20_xor`, `poly1305_mac`, `aead_seal`, `aead_open` with closed `Aead_Error` and `@(require_results)`).
- **`formula:tls`** (`library/tls/`): pure-Formula TLS 1.3 (RFC 8446) with complete IANA/RFC 8446 enumerations (`Protocol_Version`, `Content_Type`, `Alert_Level`, `Alert_Description` + `alert_description_name`, `Handshake_Type`, `Cipher_Suite`, `Named_Group`, `Signature_Scheme`, `Extension_Type`), AEAD record layer supporting `Tls_Aes_128_Gcm_Sha256` and `Tls_Chacha20_Poly1305_Sha256`, RFC 8446 Section 7.1 key schedule, minimal DER/X.509 certificate parser and self-signed Ed25519 generator, freestanding `Client_State` and `Server_State` state machines, and a thin `Tls_Stream` transport wrapper over `formula:socket`.
- **`formula:encoding`** (`library/encoding/`): freestanding, caller-buffer, zero-allocation encoders and decoders with closed `Encoding_Error` and `@(require_results)`: RFC 4648 hexadecimal (`hex_encode`, `hex_encode_upper`, `hex_decode`, `hex_encoded_len`, `hex_decoded_len`), strict Base64 and Base64URL (`base64_encode`/`decode`, `base64url_encode`/`decode`), LEB128/ZigZag varints (`uvarint_encode`/`decode`, `svarint_encode`/`decode`, `zigzag_encode`/`decode`), and bounds-checked explicit-endian binary cursors (`Binary_Reader`, `Binary_Writer` for `u8`/`u16`/`u32`/`u64` little/big endian, byte slices, and varints).
- **`formula:geometry`** (`library/geometry/`): data-oriented `f32` 2D/3D geometry built on `formula:math` `Turns`: vectors (`Vec2`, `Vec3`, `Vec4` with `dot`, `cross`, `length`, `length_squared`, `normalize`, `lerp`, `reflect`, `project`, `distance`), 2D `Rotor2` and 3D `Quat` (`quat_from_axis_turns`, `quat_mul`, `quat_rotate`, `quat_slerp`, `quat_normalize`, `quat_to_mat4`), column-major `Mat4` (`mat4_identity`, `mat4_mul`, `mat4_mul_vec4`, `mat4_translate`, `mat4_scale`, `mat4_rotate_x/y/z_turns`, `mat4_perspective_turns` with standard `[0..1]` and reverse-Z `[1..0]` depth, `mat4_look_at`, `mat4_inverse_rigid`), and bounding/intersection primitives (`Aabb2`, `Aabb3`, `Ray3`, `Sphere`, `Plane` with `aabb_contains`, `aabb_overlaps`, `aabb_union`, `ray_aabb_hit`, `ray_sphere_hit`, `plane_signed_distance`).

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
  - `command_line_arguments` / `current_working_directory` / `processor_count`
  - `path_exists` / `is_directory` / `make_directory` / `make_directory_all` / `remove_directory` / `remove_tree` / `list_directory` (`Directory_Entry`)
  - `read_entire_file` / `write_entire_file` / `remove_file` / `file_size` / `copy_file`
  - `environment_get`
  - `run_process` / `run_process_with_options` / `run_process_capture` / `run_process_capture_with_options` (`Process_Options`, `Process_Output`) / `exit_process`
  Dispatch selects `formula:windows` when `target.OS == .Windows` or when running under `--impure` `#run` on a Windows host (`compiler.HOST_OS == .Windows && target.OS == .Linux`); selects `formula:linux` on Linux; and compiles to clean failure stubs under `.Freestanding` or `.Modus` without pulling in Linux or Windows symbols (`processor_count` returns `1`). Pure builds never see host OS differences because `compiler.HOST_OS` is `.Unknown` unless `--impure` is passed.
- **`formula:linux`** (`library/linux/`): canonical x86-64 Linux syscall ABI bindings and constants used by `formula:os`, `elf_wrapper` modules, and standalone `formula:elf` executables (dispatching through `linux_slots` when bound by `elf_wrapper` or `--impure` `#run`, and falling back to direct `intrinsics.syscall` in standalone ELF binaries and tests; includes `File_Status`/`file_status`, `directory_read_entries`, `working_directory_get`, `working_directory_set`, `scheduler_affinity_get`, `process_fork`, `process_execute`, and `process_wait`).
- **`formula:windows`** (`library/windows/`): canonical Win32 x86-64 `kernel32.dll`, `user32.dll`, and `gdi32.dll` bindings used by `formula:os`, Windows PE32+ executables, and live GUI tools (including `Find_Data_W`, `Startup_Info_W`, `Process_Information`, `System_Info`, `GetFileAttributesW`, `FindFirstFileW`/`FindNextFileW`/`FindClose`, `GetCurrentDirectoryW`, `GetSystemInfo`, `GetEnvironmentStringsW`/`FreeEnvironmentStringsW`, `CreateProcessW`, `WaitForSingleObject`, `GetExitCodeProcess`, and interactive Win32 window message and virtual-key constants in `gui.fm`).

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
- **Hidden global mutable state.** PRNG state, handle pools, and interners stay explicit values passed by pointer so `#run` remains pure and multi-threaded programs share no mutable globals.
- **Radians-first trigonometry and conflated time/color scalars.** Raw `f64` angles lose exact quarter turns and invite degree/radian bugs; raw integer timestamps invite monotonic/wall-clock mixups; untyped RGB tuples invite sRGB/linear blending bugs. Explicit domain types prevent these errors at compile time.
- **POSIX / libc emulation.** `formula:os` exposes only whole-file, directory listing/stat/mkdir, command-line argument, child process, standard-stream, clock, virtual-memory, and exit primitives with explicit errors, keeping platform boundaries thin and honest.
