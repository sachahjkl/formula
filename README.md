<p align="center"><img src="docs/wordmark.svg" width="400" alt="Formula"></p>

<p align="center">
  <strong>Write systems software with explicit memory management and run your own code at compile time.</strong>
</p>

<p align="center">
  <a href="https://formula.modus.systems/guide/">Language guide</a> ·
  <a href="https://formula.modus.systems/ref/">Library reference</a> ·
  <a href="https://formula.modus.systems/benchmarks/">Benchmarks</a> ·
  <a href="https://github.com/sachahjkl/formula/releases">Releases</a>
</p>

Formula is a data-oriented language with a self-hosted compiler. The compiler writes native executables directly.
You can build it from a [plain-text hexadecimal seed](https://github.com/sachahjkl/formula/tree/master/bootstrap) without a C compiler, assembler or linker.

## Run your first program

Download the [Linux x86-64 archive](https://github.com/sachahjkl/formula/releases/latest/download/formula-linux-amd64.tar.gz)
or the [Windows x86-64 archive](https://github.com/sachahjkl/formula/releases/latest/download/formula-windows-amd64.zip).

For a Mac with Apple Silicon, follow the [installation and verification steps](docs/darwin.md).
The Darwin development archive includes both compiler builds, the standard library and the Metal pixel tests.

Extract the archive. Add the directory that contains `formula` to your `PATH`.
On Linux x86-64, you can also run `nix shell github:sachahjkl/formula`.

Save this program as `squares.fm`:

```formula
#module squares

#import "std:format"

square :: proc(value: int) -> int {
    return value * value
}

FIRST :: #run square(3)

main :: proc() {
    format.println("{} {}", FIRST, square(4))
}
```

```sh
formula run squares.fm
# 9 16
```

`#run` evaluates `square(3)` during compilation. The same procedure is available to the running program.

| Task | Command |
| --- | --- |
| Check types without generating code | `formula check squares.fm` |
| Build an optimized executable | `formula build squares.fm --release` |
| Inspect the optimizer's output | `formula ir squares.fm square --release` |
| Find a library procedure | `formula find println` |
| Run a project's tests in both modes | `formula test tests/` from the project root |
| Time each compilation phase | `formula measure src/driver --threads 1` |

## Learn the language

In `squares.fm`, replace the body of `main` with this loop:

    for [3, 4, 5] do format.println("{}: {}", it_index, square(it))

The compiler infers `[3]int`. Each iteration binds `it` to a value and `it_index` to its zero-based index.
The first line of output is `0: 9`.

| What do you need? | Read in the guide |
| --- | --- |
| Choose a fixed array or a view of existing data | [Arrays](https://formula.modus.systems/guide/#arrays) and [loops](https://formula.modus.systems/guide/#implicit-loops) |
| Find one row or query the same table repeatedly | [Search](https://formula.modus.systems/guide/#search) and [tables](https://formula.modus.systems/guide/#tables) |
| Compute a new state from the previous state | [Simultaneous updates](https://formula.modus.systems/guide/#updates) |
| Inspect a field or generate code for each field | [Reflection](https://formula.modus.systems/guide/#reflection) and [typed notes](https://formula.modus.systems/guide/#typed-notes) |
| Read a binary message and recover from incomplete input | [Wire layouts](https://formula.modus.systems/guide/#wire) and [readers](https://formula.modus.systems/guide/#readers) |
| Check a rule over many inputs and reproduce a failure | [Properties](https://formula.modus.systems/guide/#properties) and [replay](https://formula.modus.systems/guide/#replay) |

For an existing codebase, preview edits with `formula migrate src`.
Read the [migration guide](https://formula.modus.systems/guide/#upgrade) before you apply them.

The experimental [structured source commands](docs/structured-source.md) keep a project, its resources and its history in one file.
Build it directly, edit the graph, inspect compiler performance or regenerate `.fm` files for other tools.

## Update an installation

If you installed Formula with Nix, update it through Nix.
For an extracted release, run `formula upgrade --check` to check for a newer version.
Close other programs that use the installation. Run `formula upgrade` to install the signed release.
The compiler replaces `library/`, `src/` and its executable. Keep your own files outside these directories.
It updates `share/lpf/providers/formula.lpf` only if the installed file matches the release template for the running version.
It preserves local edits, missing manifests, other providers and examples.

The 0.23.0 installer leaves the LPF manifest at 0.23.0 when it installs 0.24.0.
If you use LPF, extract the signed 0.24.0 archive into a new directory.
Point your editor at that installation. The `--force` option preserves a manifest with a different version.

If an upgrade stops, keep `.formula-upgrade-lock` and the private `.formula-upgrade-*` folder until you check the installation.
Confirm that the installer has stopped. Copy the installation, including the hidden folders, before changing anything.
The `backup/` folder holds previous files. The `stage/` folder holds files from the new archive.
If you cannot confirm that the replaced components match, extract a fresh release into a new directory.

## Start a project

For a minimal program, run `formula init hello`, then `formula run hello/src`. Both commands work offline.

For an offline form, run `formula init my_app --template ui`, then `formula run my_app/src`.
The standard library draws the widgets on the CPU. The window uses Wayland, X11 or Win32.
The build needs no C toolchain, window toolkit or system fonts. Try the
[signal generator](https://github.com/sachahjkl/formula/tree/master/examples/ui),
[icon gallery](https://github.com/sachahjkl/formula/tree/master/examples/icons),
[palette inspector](https://github.com/sachahjkl/formula/blob/master/examples/inspector/main.fm) or
[shared frame viewer](https://github.com/sachahjkl/formula/tree/master/examples/frame_viewer).

### Use a Trame checkout

The Trame template requires a compatible source. Trame v0.412.0 and v0.431.0 use `#optional_ok`,
which this compiler rejects with E3375. If you have no compatible checkout, use `--template ui`.

If `./trame` holds a compatible Git checkout, create the project from its current commit:

```sh
formula init my_app --template trame --source ./trame
formula vendor check my_app
```

`init` copies `templates/formula/main.fm` to `src/main.fm`. It ignores uncommitted changes.
`vendor check` verifies the files against `lexicon.lex` and `pins.lex`. It does not compile them.
If the commit is private, keep `vendor/` with the project.

On Linux, install the client libraries for your display server. If Trame names the shared libraries
directly, for example `libc.so.6`, run:

```sh
formula build my_app/src --define THREADS_PTHREAD=true -o my_app/main
./my_app/main --smoke
formula run my_app/src --define THREADS_PTHREAD=true -- --smoke
```

If Trame imports `system:c`, install `cc` and use the system linker.
On Linux, `--emit obj` sets `THREADS_PTHREAD=true`.

```sh
formula build my_app/src --emit obj -o my_app/main.o
cc -no-pie my_app/main.o -lm -ldl -lpthread -o my_app/main
./my_app/main --smoke
```

On Windows, run `formula build my_app/src -o my_app/main.exe`. Run `my_app\main.exe --smoke` to present one frame and exit.
On either system, omit `--smoke` to keep the window open.

## What the compiler does

- **Memory.** Pass an allocator to a procedure or set it in the implicit context. Use slices to borrow contiguous data.
- **Compile-time execution.** Use `#run` to compute values and `#insert` to generate source. A [build program](https://github.com/sachahjkl/formula/blob/master/tools/formulatool/build.fm) can compile another module and inspect its [build result](https://formula.modus.systems/ref/base/compiler/).
- **Code generation.** The [checker](src/checker/) and [SSA optimizer](src/ir/) feed the [backends](src/backend/). The compiler emits Linux ELF, Windows PE, macOS Mach-O, Modus modules and freestanding WebAssembly. See [target support](src/md/infrastructure/backends.md).
- **Reproducibility.** The test suite compares compiler output across worker counts. The bootstrap checks that two successive builds of the compiler produce identical bytes in each mode.

## Library and performance

<!-- formulatool readme -->

The [standard library](https://formula.modus.systems/ref/) contains **203 modules**.

On 2026-12-16, Formula 0.21.0 (`2a5cff8`) used **1.050×** the user CPU cycles of C across **32 programs**.
This is the geometric mean of the per-program ratios, using the best of 5 runs on Intel(R) Xeon(R) E-2388G CPU @ 3.20GHz with clang version 18.1.8.

<!-- end formulatool readme -->

See [each workload](https://formula.modus.systems/benchmarks/), the [raw counts](https://github.com/sachahjkl/formula/blob/master/benchmarks/results.tsv)
and the [measurement method](https://github.com/sachahjkl/formula/blob/master/benchmarks/README.md).
The ratios measure the generated programs. Use `formula measure` to time the compiler itself.
To compare worker counts on the compiler sources, run `./build/formulatool measure --scaling` after building from source.

To measure the cost of loading many files, run these commands after building from source:

```sh
./build/formulatool measure                 # One million lines in one file
./build/formulatool measure --many-files    # Same procedures in 2,048 files across 32 modules
```

The tool generates the sources before timing starts. Add `--scaling` to `--many-files` to compare worker counts.

## Building from Source

### Inspect a build

Formula has two views in one window: **Source** and **Build**.
To start in **Build**, add `--gui` to the build command. The first invocation compiles the interface.
Use `--cache never` to see all phases even when the output is already cached.

```sh
formula build src/driver --gui
formula build src/driver --gui --release
formula build src/driver --gui --target windows
formula build src/driver --gui-capture overview.png
```

For `--gui-capture`, specify a new file in an existing folder. Formula saves the PNG without opening a window.
The capture cannot replace a source file, an executable or a previous image.

With `--gui`, Formula starts the build immediately. Press **Ctrl+R** to repeat the same command.
Select a procedure, then select **Source** to read the code from the report.
Formula keeps the report open even if the file changes on disk.
Press **Ctrl+P** to find another procedure. Select **Build** or press **Escape** to return to the previous page.
If the report has no source, Formula disables **Source**.

To edit a [structured project](docs/structured-source.md#open-a-compiler-graph), start with `formula source open`.
In an in-place session, select **Build** to compile the checked graph. Select **Source** to resume editing.
Both views share the theme, zoom and procedure selection. Narrow windows show icons in place of labels.

To embed an inspector, call `open_view` in `std:devenv/build/view` with a compile callback.
For a report without a window, call `compile` or `compile_workspace` in `formula:inspect`.
Release the report with `destroy` in `std:devenv/build/report`.

To inspect a self-build, run this command from the repository root with the current compiler:

```sh
./build/formula run build.fm --define GUI=true
```

Select **Start** or press **Ctrl+R**. The window shows the time spent loading, checking and generating code for `src/driver`.
Press **Ctrl+P** to find a view, procedure, declaration, input, diagnostic or binary region.
Right-click a procedure in the ranking or procedure list to choose a destination.
Use **Alt+Left** and **Alt+Right** to revisit views and procedures within the current build.

- **Summary**: Select a baseline in **Compare**. Follow a size change from a module to a procedure in **Treemap**. **History** keeps the last 16 successful builds in this session. Use **In memory** to run a pure build program against a closed file table and inspect its outputs.
- **Inspect**: Open **Binary**. Enter a virtual address (RVA for PE), or prefix a file offset with `+`. Select a section or resource to inspect its bytes.
- **Explore**: Compare source, IR and assembly. Follow calls, paths from entry points, generic instances and string references. Try a different field order in **Structures** without changing the source. Use **Dependencies** to find importers and shortest paths.
- **Trace**: Rank procedures by generation time. Zoom into worker activity. Inspect compiler phases, compile-time execution and arena use. The arena samples show usage at each measurement point. Select **Typing → Replay check** to measure exclusive worker time by expression family.
- **Passes**: Inspect inline decisions, IR changes and register allocation for the selected procedure. A release replay shows a separate optimization run. **Code** shows assembly from the original executable. Use **Phi copies** to follow read dependencies, scratch saves and emission order on AMD64.

For analysis without a window, import [`std:devenv/build/profile`](library/devenv/build/profile/).
For example, pass `result.procedures` from `base:compiler` to `profile.procedure_summary` to get size counts and the largest procedures.
The [tests](https://github.com/sachahjkl/formula/blob/master/tests/build_profile_sizes.fm) show how to compare snapshots and build a treemap.

The view starts in dark mode. Use the toolbar to switch themes without rebuilding.
To inspect a Windows build on Linux, add `--define BUILD_WINDOWS=true`. For a Linux build on Windows, use `--define BUILD_WINDOWS=false`.
For headless captures, add `--define HEADLESS=true`. The images go to `build/build-view*.png`.

### Build the compiler

On Linux x86-64, build the self-hosted compiler with Nix:

```sh
nix build .#default
./result/bin/formula --version
./result/bin/formula test tests
```

To cross-compile the compiler for Apple Silicon, use an existing compiler in `build/`:

```sh
mkdir -p build/darwin
FORMULA_ROOT="$PWD" ./build/formula build src/driver --target darwin-arm64 --out build/darwin/formula
```

The output is a Mach-O executable with an ad hoc signature. The root build program writes the same executable:

```sh
FORMULA_ROOT="$PWD" ./build/formula build build.fm --target darwin-arm64 --out build/darwin
```

To cold-start from the zero-C Trusting-Trust bootstrap (`bootstrap/`), build `build/formula`, `build/formula-debug`, and `build/formulatool`, and verify the debug and release fixed points:

### Linux (Zero Installed Compilers Required)

```sh
# 1. Zero-C bootstrap chain (hex0 -> hex2 -> m0 -> proto -> bridge -> seed -> bootstrap)
sh bootstrap/linux/bootstrap.sh

# 2. Build the compiler (debug and release) and project tool
./build/bootstrap/stages/bootstrap --threads 1 build src/driver -o build/formula-debug
./build/formula-debug build src/driver -o build/formula --release
./build/formula build tools/formulatool/build.fm --release --out build

# 3. Verify debug & release fixed points and run the full test suite
./build/formulatool build
./build/formulatool test
```

### Windows (Stock PowerShell — Zero Installed Build Tools)

```powershell
powershell -ExecutionPolicy Bypass -File bootstrap\windows\bootstrap.ps1
.\build\bootstrap\stages\bootstrap.exe --threads 1 build src\driver -o build\formula-debug.exe
.\build\formula-debug.exe build src\driver -o build\formula.exe --release
.\build\formula.exe build tools\formulatool\build.fm --release --out build
.\build\formulatool.exe build
.\build\formulatool.exe test
```

After `formulatool build`, the verified binaries live at the root of `build/` (`build/formula`, `build/formula-debug`, `build/formulatool`), while seed and fixed-point intermediates stay under `build/bootstrap/`.

## Keep the reference current

Run `./build/formulatool readme` after adding or removing library modules.
Run `./build/formulatool check` to detect stale generated text.
Run `./build/formulatool docs-verify` to check examples, symbol links and the site.

## Ecosystem

Formula compiles systems and desktop software:

- **modus**: a capability-based operating system that uses Formula for its kernel, modules and UEFI boot application.
- **Lex**: a structured configuration and manifest language (`lexicon.lex`, `pins.lex`) for pinned builds and reproducible dependency graphs.
- **Native GUI applications**: freestanding libraries (`canvas`, `font`, `image`, `audio`, `http`, `tls`) paired with direct Linux/Windows bindings and `vendor/` C FFI.

## Examples

Both release archives include these examples:

- [Hello](examples/hello/) prints a message. [Commands](examples/commands/) builds a table of procedures marked with `@(command)`.
- [Assertions](examples/assert/) and [bounds checks](examples/bounds/) show how to handle failures at run time.
- [Configuration](examples/config/) reads a setting by name and converts between dotted keys and absolute groups.
- [OS services](examples/stdlib_os/) uses the standard library. The [Linux](examples/linux_system/) and [Windows](examples/windows_system/) examples call system APIs directly.
- [Metal](examples/metal/) checks a CoreGraphics bitmap fill on Apple Silicon. If Metal has a device, the example reads a Metal texture into the bitmap and checks its pixels. It opens no window.
- [Visualiser](examples/visualiser/) opens an interactive canvas. [EFI hello](examples/efi_hello/) builds a UEFI application.

The [repository](https://github.com/sachahjkl/formula/tree/master/examples) also has examples for
[networking](https://github.com/sachahjkl/formula/tree/master/examples/http_server),
[image generation](https://github.com/sachahjkl/formula/tree/master/examples/image_gen),
[terminal output](https://github.com/sachahjkl/formula/tree/master/examples/term_demo),
[media and archives](https://github.com/sachahjkl/formula/tree/master/examples/media_kit),
[Raylib](https://github.com/sachahjkl/formula/tree/master/examples/raylib) and
[booting Modus](https://github.com/sachahjkl/formula/tree/master/examples/modus_boot).

## Documentation & AI Agents

- **Website & API Reference**: [formula.modus.systems](https://formula.modus.systems/)
- **Language Guide**: [docs/README.md](https://github.com/sachahjkl/formula/blob/master/docs/README.md)
- **Design & Architecture Intent**: [src/md/README.md](src/md/README.md)
- **Roadmap & Changelog**: [ROADMAP.md](https://github.com/sachahjkl/formula/blob/master/ROADMAP.md) & [CHANGELOG.md](https://github.com/sachahjkl/formula/blob/master/CHANGELOG.md)
- **For AI Agents**: Point coding agents at [formula.modus.systems/SKILL.md](https://formula.modus.systems/SKILL.md) (compiler-verified examples and CLI rules).

## Credits

- [Odin](https://odin-lang.org), by Ginger Bill: base syntax and data-oriented design.
- Jai, by Jonathan Blow: implicit context, `#run`, and programmable build workspaces.
- [The RAD Debugger](https://github.com/EpicGamesExt/raddebugger): arena and scratch-arena memory architecture.
- Braun et al., [Simple and Efficient Construction of SSA Form](https://doi.org/10.1007/978-3-642-37051-9_6): SSA construction.
- [Latin Modern](https://www.gust.org.pl/projects/e-foundry/latin-modern), by GUST: typeface of the wordmark.

## License

MIT — see [LICENSE](LICENSE).
