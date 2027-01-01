# Try Formula on Apple Silicon

Use an Apple Silicon Mac with macOS 13 or later. These steps check a development build.
The compiler writes Mach-O executables and objects directly. It needs no SDK or external linker for these steps.

## Check the archive

Open the [Darwin arm64 workflow](https://github.com/sachahjkl/formula/actions/workflows/darwin.yml).
Select a run on `master`. Download its `darwin-arm64` artifact and extract the ZIP file.
Compare the archive hash with the value in the Linux packaging step.

```sh
shasum -a 256 formula-darwin-arm64.tar.gz
mkdir formula-mac
tar -xzf formula-darwin-arm64.tar.gz -C formula-mac
cd formula-mac
uname -m
sw_vers -productVersion
codesign --verify --strict --verbose=2 ./formula
./formula --version
```

`uname -m` must print `arm64`. The compiler version must match `version.txt`.
The part after `+` identifies the Git revision in `revision.txt`.
The ad hoc signature checks the file contents. It does not certify the publisher.
If macOS blocks execution, check the download source and the archive hash before approving the executable.

## Compile a program

Keep `library` and `src` next to `formula`. Clear `FORMULA_ROOT` to use the copy in the archive.

```sh
unset FORMULA_ROOT
./formula build examples/hello/src -o hello
./hello
echo $?
./formula run tests/darwin/calls.fm narrow -- -120 5888
./formula run examples/config/src main examples/config/services.variables network.tls.provider
./formula test tests/stdlib_encoding_config.fm --cache never
./formula test tests/config_example.fm --cache never
./formula test tests/darwin/process.fm --cache never
./formula test tests/darwin/process_info_darwin.fm --cache never
./formula test tests/darwin/mount_darwin.fm --cache never
./formula test tests/darwin/publication_darwin.fm --cache never
./formula test tests/darwin/signals_darwin.fm --cache never
./formula test tests/os_pipe.fm --cache never
./formula test tests/stdlib_ssh_destination.fm --cache never
./formula test tests/darwin_syscall.fm --cache never
./formula test tests/x11_protocol.fm --cache never
./formula test tests/sync_wait_contract.fm --cache never
```

`hello` prints `hello from formula` and exits with status `7`.
The named procedure prints `-97`. The configuration example prints `openssl` without loading a provider.
The process tests check argument passing, streams, working directories and timeouts.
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

Run both programs. Check each status immediately after the command.

```sh
./tests/metal_darwin
echo $?
./formula build examples/metal -o metal
./metal
echo $?
```

Both programs run without a window. The first checks clipping, blending, row padding and a second clear.
The example checks the pixels in a CoreGraphics bitmap.
Both use the vertex and fragment libraries compiled from `library/render/shaders/quad.bento`.

| Status | Meaning |
|---|---|
| `0` | The GPU returned the expected pixels. |
| `77` | No Metal device was available. The pixel check did not run. |
| Other | The program failed. Record the program name, status and diagnostic output. |

## Rebuild the compiler

Use a separate directory for each build. Compare both outputs with the compiler in the archive.

```sh
mkdir one many
revision=$(cat revision.txt)
./formula --threads 1 build src/driver --define "FORMULA_COMMIT=$revision" -o one/formula --cache never
./formula --threads 16 build src/driver --define "FORMULA_COMMIT=$revision" -o many/formula --cache never
codesign --verify --strict one/formula
cmp formula one/formula
cmp one/formula many/formula
```

Each successful `cmp` prints nothing and exits with status `0`.
If a command fails, include the workflow run, macOS version, exact command and first diagnostic in the report.

## Run the fiber and HTTP tests

Run these commands from the archive directory. The server tests listen on the loopback interface.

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

The object exports `formula_report` for a C caller. The [native workflow](../.github/workflows/darwin.yml) links the caller with Clang.
The archive also contains `import_pointer.o`. On a Mac with the Command Line Tools, check its link-time addresses:

```sh
xcrun clang -arch arm64 -mmacosx-version-min=13.0 import_pointer.o tests/data/import_pointer/caller.c -o import-pointer
./import-pointer
```

The caller checks that the first Formula call writes both fields of its C variable and returns the second field's address.

## Check 128-bit C variadic arguments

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
