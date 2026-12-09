# The command line and the commands as procedures

Status: **Decided on 2026-12-09 (the owner approved the design and its place in the order), not implemented.** It starts after [tests_as_code.md](../infrastructure/tests_as_code.md), in parallel with the round of performance. The library side is [terminal.md](terminal.md).

## Purpose

- **A command is a procedure.** `formula build`, `check`, `test`, `run`, `ir`, `measure`, `docs`, `fmt` and `upgrade` are procedures with a typed record of options and a typed result. A program calls them with no command line: Modus, which has no processes and no `argv`, the language provider, and build programs.
- **The command line is a thin layer.** It turns `argv` into one call, and the reporter into what the person or the tool reads.
- **Each command has its own flags.** A flag that only `build` reads appears only in `formula build --help`.
- **The output is rich for a person and exact for a tool.** On a terminal: colors, a live region, tables. In a pipe or with `--format json`: one event per line, with no decoration.

## Today

- `src/driver/main.fm` compares `argv` with string literals. One flat list of flags serves every command; `--private` (docs only) and `--emit-obj` (build only) appear in the help of each.
- `formula build --help` reads `--help` as a path and fails.
- The flags of `measure` and `fmt` are written in the usage text by hand.
- `std:command_line` has a declarative parser (`Flag_Spec`, `Subcommand_Spec`, a help writer) that the compiler does not use.
- The commands are `command_*` procedures that read globals of the driver (`g_release_mode`, `g_thread_count`). [backends.md](../infrastructure/backends.md) keeps `src/driver` private, so no program can call `build`.
- `formula test` prints `N of M test files pass`. A build prints nothing on success.

## Decisions

### The commands

- **`formula:commands`** holds one procedure for each command:

  ```formula
  build :: proc(options: Build_Options, reporter: Reporter) -> Build_Result
  test  :: proc(options: Test_Options, reporter: Reporter) -> Test_Result
  ```

  A command reads no global. The options of the target (the system, the processor, the mode) are fields of its record.
- **A `Reporter` receives events as data**: a phase starts or ends, a counter moves (files read, procedures generated, tests done), a diagnostic, a result. Each event is a record; the reporter does not format.
- **Four reporters**: the terminal of a person ([terminal.md](terminal.md)), JSON lines for a tool or CI (`--format json`), the language provider, and a recorder for the tests of the compiler, which compare the events.
- **The workers of the compiler never wait on a reporter.** They raise counters; the reporter reads them on its own schedule. The order of the events that a result depends on (diagnostics, results) is the order of the source, for any count of threads.

### The command line comes from the records of options

- **`std:command_line` reads a record of options at compile time** with `#for f in #fields(T)` ([data_oriented_constructs.md](data_oriented_constructs.md), section 8):
  - the name of a field gives the long flag (`debug_info` gives `--debug-info`);
  - its type gives the value: `bool` a switch, an enumeration a choice, `string`, an integer, a list of repeated values;
  - its typed note `@(command_line.Flag{short = 'o', group = "Output", value_name = "path"})` gives the short form, the group and the name of the value ([notes.md](notes.md));
  - its doc comment gives the help text;
  - its default value in the record is the default that the help shows.
- **One record of global flags** (`--color`, `--format`, `--threads`, `--quiet`, `--verbose`) is accepted before or after the command. Each command adds its own record. The same name in both is a compile-time error.
- **Positional arguments** are fields with the note `@(command_line.Argument)`, in the order of the record.
- **The parser gives typed errors**: an unknown command or flag, a missing value, a value outside its choices. Each proposes the closest name, with the distance of [diagnostics.md](diagnostics.md).
- **Help and completion come from the same records**: `formula --help`, `formula <command> --help`, and `formula completion <shell>` for bash, zsh, fish and PowerShell.
- Refused: **a table of flags written by hand** next to the record. Two descriptions of one flag drift apart.
- Refused: **reflection at run time.** `#fields` gives the parser as straight code, with no type tables in the program.

### The output

- **The head of a diagnostic keeps its form** ([diagnostics.md](diagnostics.md)): `path:line:column: message`, on one line, which editors and `grep` read. On a terminal, the lines below it get colors, the lines of the source around the place, a label under the span, and the `help:` and `note:` lines.
- **A command ends with one line that says its result**: `✓ Built build/formula  5.7 MiB  in 0.32 s`, or the count of errors and the time to the first one.
- **`formula test`** shows the files as they end, then each failure in full: the procedure, the value expected and the value got, the place. It ends with the counts (failed, passed, known faults), the time, and the slowest files.
- **An internal compiler error is shown as one**: a box that says it is a fault of formula, the procedure, the construct, the line of the compiler that refused, and the command that writes a reduced case.
- **`--format json`** writes the same events as one JSON object per line: `phase`, `progress`, `diagnostic` (with its place, its labels and its suggestions with their replacement), `result`. Its fields are stable after 1.0.
- **Decoration needs a terminal.** In a pipe, in CI, or with `NO_COLOR`, the output is plain lines with the same words; the live region does not exist.

## Steps

1. The records of options and the procedures of `formula:commands`; `src/driver/main.fm` calls them. The behaviour stays the same.
2. `std:command_line` from records: scoped flags, help, the closest name, completion. `main.fm` loses its string compares.
3. The reporters: plain, JSON lines, recorder; the tests of the compiler read the recorder.
4. The terminal reporter on `std:term`: the live region, the summaries, the diagnostic frame, the box of an internal error.
5. `formula report` writes a reduced case of an internal error.
