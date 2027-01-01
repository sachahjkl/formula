# Formula on Apple Silicon

Use an Apple Silicon Mac with macOS 13 or later. The compiler writes Mach-O executables and objects directly.
Only the C link tests need the Apple Command Line Tools.

## Choose an archive

Check the assets of the [release](https://github.com/sachahjkl/formula/releases) you want to install.
If it lists `formula-darwin-arm64.tar.gz`, download that file and its `.sha256` file.
Run `shasum -a 256 -c formula-darwin-arm64.tar.gz.sha256` before extraction.
Extract the archive. Enter the directory that contains `formula`, `library` and `src`.
The release includes the optimized compiler. Use `./formula upgrade --check` to check for a newer release.

For the [structured source package](structured-source.md#use-the-structured-source-archive), choose `formula-structured-darwin-arm64.tar.gz`.
To update a structured installation, extract the new structured archive into a separate directory.

If the release has no Mac archive, use a development build. For the full test suite below, use that build too.
Open the [Darwin arm64 workflow](https://github.com/sachahjkl/formula/actions/workflows/darwin.yml).
Select a successful run on `master`. Download its `darwin-arm64` artifact and extract the ZIP file.
Compare the SHA-256 digest of the tar archive with the value in the Linux packaging step.

```sh
shasum -a 256 formula-darwin-arm64.tar.gz
mkdir formula-mac
tar -xzf formula-darwin-arm64.tar.gz -C formula-mac
cd formula-mac
```

## Check the compiler

Run these checks in the directory that contains `formula`.

```sh
uname -m
sw_vers -productVersion
codesign --verify --strict --verbose=2 ./formula
./formula --version
```

`uname -m` must print `arm64`. For a development build, compare the compiler version with `version.txt`.
The part after `+` must match the Git revision in `revision.txt`.
The ad hoc signature checks the file contents. It does not certify the publisher.
If macOS blocks execution, check the download source and the archive hash before approving the executable.

## Compile a program

Keep `library` and `src` next to `formula`. Clear `FORMULA_ROOT` to use the copy in the archive.

```sh
unset FORMULA_ROOT
./formula build examples/hello/src -o hello
./hello
echo $?
```

`hello` prints `hello from formula` and exits with status `7`.
Both archive types include the [Metal example](#check-the-gpu).
The `-g` flag does not add source line tables to Mach-O objects or executables.

## Run the development tests

Use the development archive for the remaining commands that refer to `tests/`.

```sh
./formula run tests/darwin/calls.fm narrow -- -120 5888
./formula run examples/config/src main examples/config/services.variables network.tls.provider
./formula test tests/stdlib_encoding_config.fm --cache never
./formula test tests/config_example.fm --cache never
./formula test tests/relative_pointers.fm --cache never
./formula test tests/relative_call_arguments.fm --cache never
./formula test tests/relative_nil.fm --cache never
./formula test tests/darwin/process.fm --cache never
./formula test tests/darwin/process_streams_darwin.fm --cache never
./formula test tests/darwin/process_info_darwin.fm --cache never
./formula test tests/darwin/mount_darwin.fm --cache never
./formula test tests/darwin/publication_darwin.fm --cache never
./formula test tests/darwin/signals_darwin.fm --cache never
./formula test tests/os_pipe.fm --cache never
./formula test tests/darwin/lpf_mapping_darwin.fm --cache never
./formula test tests/lpf_process.fm --cache never
./formula test tests/lpf_supervisor.fm --cache never
./formula test tests/lpf_snapshot.fm --cache never
./formula test tests/lpf_provider_actions.fm --cache never
./formula test tests/darwin/lpf_owner_darwin.fm --cache never
./formula test tests/stdlib_ssh_destination.fm --cache never
./formula test tests/darwin_syscall.fm --cache never
./formula test tests/x11_protocol.fm --cache never
./formula test tests/sync_wait_contract.fm --cache never
```

The named procedure prints `-97`. The configuration example prints `openssl` without loading a provider.
The process tests check argument passing, streams, working directories and timeouts.
They check that a child receives an explicitly redirected pipe even when its descriptor has the close-on-exec flag.
The LPF tests start the language provider, check a diagnostic for an unsaved document and stop the provider.
They also check shared memory, notifications between processes and startup with closed standard streams.
The pack tests use a temporary project. They check approval and verify that the launcher and driver stop when the editor exits.
The metadata tests query the test program and its child. The mount tests read `/` and the cached mount table.
The publication test renames an open directory and checks where new files appear.
It also checks that an exclusive rename preserves an existing file.
The signal tests check that a protected pipe writer reports `EPIPE` and preserves the process signal handler.
The pipe tests read buffered data before and after the writer closes.
The SSH tests parse destinations without opening a connection.
The compiler rejects direct calls and aliases of `base:intrinsics.syscall` on Darwin with `E4197`.
Use `std:sys/posix` or `std:sys/darwin` for system calls.
The X11 tests check protocol fields without connecting to a display.
The synchronization tests check expired waits and available semaphore permits.

## Read process and volume information

Call `os.process_list` to list visible process IDs. Free the result with `memory.free_slice` and the same allocator.
Use `os.process_info_by_pid` to request `.Executable_Path`, `.Working_Dir`, `.PPID` or `.Priority` (the signed nice value).
Check `info.fields` before reading each field. A missing path stays absent. Other selectors return no fields on macOS.
If macOS refuses the initial process query, the call returns an error.
Release the result with `os.process_info_destroy` and the same allocator.

The process can change its executable or working directory between queries. An ID can be reused after a process exits.
Darwin does not support `os.process_open` or `kill_with_parent`.

In `std:sys/darwin`, call `statfs` for a path or `fstatfs` for an open descriptor.
For a cached list, call `getfsstat` with `MNT_NOWAIT`. A null buffer returns a record count.
Pass the buffer size in **bytes**. The result counts complete `File_System_Status` records.
If the buffer fills, retry with more space. Bound the number of retries because mounts can change.
On failure, these calls return `-1` and set `errno`. Keep mount sources private. Network paths can include account names.

## Check the GPU

Build and run the example from either archive. Check the exit status immediately.

```sh
./formula build examples/metal --release -o metal
./metal
echo $?
```

The example opens no window. It checks the row stride and format that CoreGraphics reports.
It fills the bitmap with opaque red through CoreGraphics and checks that every pixel has BGRA bytes `00 00 ff ff`.
If a Metal device is available, the example writes the Metal output to the same bitmap and checks those pixels separately.

| Example status | Meaning |
|---|---|
| `0` | The CoreGraphics and Metal checks passed. |
| `1` | The Metal renderer did not initialize. |
| `2` | CoreGraphics did not create an RGB color space. |
| `3` | CoreGraphics did not create a bitmap context. |
| `4` | The bitmap context did not provide pixel storage. |
| `5` | The Metal readback failed. |
| `6` | The Metal pixels did not match the reference image. |
| `7` | CoreGraphics reported a row stride that does not match the packed Metal output. |
| `8` | CoreGraphics reported unexpected bitmap format flags. |
| `9` | The CoreGraphics fill did not match the opaque red BGRA8 pixel. |
| `77` | The CoreGraphics checks passed. No Metal device was available. |

In the development archive, run `./tests/metal_darwin` and `./tests/metal_darwin-release`. Check each exit status.
Both programs check clipping, blending, row padding and a second clear.
They compare images, masks and gradients with the software renderer. They also check which pixel a large clipped image selects.
Both use the vertex and fragment libraries compiled from `library/render/shaders/quad.bento`.

| Status | Meaning |
|---|---|
| `0` | The GPU returned the expected pixels. |
| `77` | No Metal device was available. The pixel check did not run. |
| Other | The program failed. Record the program name, status and diagnostic output. |

The development archive includes tests for upload limits and rejected draws. These checks also run without a GPU.
If Metal is available, the tests submit one solid rectangle. A 111-byte limit must leave the pixel unchanged.
At 112 bytes, the pixel must turn red. A clear with a zero-byte limit must turn it blue.

```sh
./formula build library/render/metal --test --cache never -o metal-tests
./metal-tests
./formula test tests/stdlib_render_tiles.fm --cache never
```

The first program checks three cases. The tile tests compare the same scene with software rendering, byte for byte.

## Rebuild the compiler

In a fresh development archive, make working copies of both compilers.
The tool runs each compiler with one worker and then with sixteen workers.
Each build replaces the running executable. The tool checks its signature, version and bytes against the original.
The release compiler also runs `build.fm` once in each mode. The tool compares each result with the direct build of `src/driver`.
Both methods use the revision in `revision.txt` with the compiler cache disabled.

```sh
unset FORMULA_ROOT
mkdir build
cp formula formula-debug formulatool build/
./build/formulatool test-step apple_compiler
./build/formulatool test-step upgrade
```

The upgrade test installs a signed test archive in a temporary directory. It needs no network access.
If a command fails, include the workflow run, macOS version, exact command and first diagnostic in the report.

## Run the fiber and HTTP tests

Run these commands from the development archive directory. The server tests listen on the loopback interface.

```sh
unset FORMULA_ROOT FORMULA_TEST_FILTER FORMULA_TEST_TRAP
./formula test tests/stdlib_fiber.fm --cache never
./formula test tests/darwin/reactor_darwin.fm --cache never
./formula test tests/darwin/fiber_fault_darwin.fm --cache never
./formula test tests/stdlib_http_server.fm --cache never
```

The fault tests intentionally stop a child process with `SIGSEGV`. macOS can write a crash report for that child.
If the process already handles `SIGSEGV` or `SIGBUS`, `fiber.scheduler_run` returns `false` and leaves those handlers in place.
If the calling thread blocks either signal, the scheduler refuses to start. Keep its signal mask and the process handlers stable during the run.
If the event queue fails, `fiber.scheduler_run` returns `false`. Destroy the scheduler before starting another run.
Call `http.server_listen` once per server. A second call returns `.Invalid_Argument` and leaves the first listener open.
After `http.server_shutdown`, join the server thread before calling `http.server_destroy`.

## Cross-compile from another host

In the repository, use `--target darwin` or `--target darwin-arm64`.
The deployment target defaults to `13.0`. To raise it, pass `--os-minimum` with a major, minor and optional patch number.

```sh
./build/formula build examples/metal --target darwin -o build/metal
./build/formula build tests/darwin/interop.fm --target darwin --emit obj -o build/interop.o
```

The object exports `formula_report` for a C caller. The [native workflow](https://github.com/sachahjkl/formula/blob/master/.github/workflows/darwin.yml) links the caller with Clang.
The development archive also contains `import_pointer.o`. On a Mac with the Command Line Tools, check its link-time addresses:

```sh
xcrun clang -arch arm64 -mmacosx-version-min=13.0 import_pointer.o tests/data/import_pointer/caller.c -o import-pointer
./import-pointer
```

The caller checks that the first Formula call writes both fields of its C variable and returns the second field's address.

## Check calls between C and Formula

On Apple Silicon, use a fresh development archive and the Xcode Command Line Tools.
If you already made the working copies in [Rebuild the compiler](#rebuild-the-compiler), run only the last command.

```sh
unset FORMULA_ROOT
mkdir build
cp formula formula-debug formulatool build/
./build/formulatool test-step c_abi
```

In debug and release modes, the tool checks each Formula object at one and sixteen workers.
It compares the bytes with the reference in `c-abi/`, links with Apple Clang and verifies the signature before execution.
The tests cover variadic arguments, generic imports, vectors and records with empty array fields.
They check the alignment of globals, thread-local variables, local variables and indirect results in packed fields.
They also check stack arguments after a register bank runs out of space.

To prepare the references on Linux, run `./build/formulatool test-step apple_abi` in the same revision of the repository.
The development archive includes the contents of `build/darwin/c-abi/`.

### Check 128-bit C variadic arguments

Cross-compile the Formula caller. Link it with the independent C reader on Apple Silicon:

```sh
./build/formula --threads 2 build tests/darwin/vararg_wide.fm --target darwin-arm64 --emit obj -o build/vararg-wide.o
xcrun clang -arch arm64 -mmacosx-version-min=13.0 -std=c17 -Wall -Wextra -Werror \
  build/vararg-wide.o tests/darwin/vararg_wide_witness.c -o build/vararg-wide
./build/vararg-wide
```

On Linux amd64, build and run the same witness against the SysV ABI:

```sh
./build/formula --threads 2 build tests/darwin/vararg_wide.fm --target linux-amd64 --emit obj -o build/vararg-wide.o
cc -std=c17 -Wall -Wextra -Werror -no-pie \
  build/vararg-wide.o tests/darwin/vararg_wide_witness.c -o build/vararg-wide
./build/vararg-wide
```

### Check C vector arguments and results

The witness uses Clang vectors with the same lane widths and memory layout as their Formula types.
Darwin passes a standalone 2- or 4-byte vector in a general register or a 4-byte stack slot.
It returns that vector in the SIMD bank. A struct with these vectors as fields follows the ordinary aggregate rules.
Vectors of 32 and 64 bytes use 16-byte alignment in memory. An explicit `#align` on a record can require more.

On Apple Silicon, link the Formula object with the C witness and run it:

```sh
./build/formula --threads 2 build tests/darwin/short_vectors.fm --target darwin-arm64 --emit obj -o build/short-vectors.o
xcrun clang -arch arm64 -mmacosx-version-min=13.0 -std=c17 -Wall -Wextra -Werror \
  build/short-vectors.o tests/darwin/short_vectors_witness.c -o build/short-vectors
./build/short-vectors
```

The witness checks calls in both directions. It reads every returned lane and checks scalar arguments after vectors.

### Check data alignment

Darwin arm64 preserves static alignment up to 16 KiB when the loader moves the image.
For a larger static alignment, the compiler reports `E7104`. This limit also applies to Mach-O objects.
Local variables can request larger alignments. The stack test checks a 32 KiB local with two incoming stack addresses.

Thread-local variables can also request larger alignments. Formula rounds each address within its reserved slot.
The per-thread template includes the alignment padding. Its size limit is 4 GiB minus one byte.
When you link Mach-O objects, the limit applies to the combined template, including initialized thread-local data.
The C witness checks that an initialized byte and a Formula variable aligned to 32 MiB can share a template.

When you emit an object, keep each initialized pointer on a four-byte boundary and within one page.
`E7106` gives the byte offset in `__data` when the object layout violates either rule.
If the linker chooses the page offset, only the linker can detect a crossing.
For a `#packed` record, align each pointer field to eight bytes or store the pointer separately.
These rules apply to the location that holds the pointer. The target address can be unaligned.

To check the standalone programs and the workspace writer on Apple Silicon, run these commands from the development archive:

```sh
./tests/aligned_globals
./tests/aligned_globals-release
./tests/aligned_thread_locals
./tests/aligned_thread_locals-release
./formula test tests/darwin_workspace.fm --cache never
```
