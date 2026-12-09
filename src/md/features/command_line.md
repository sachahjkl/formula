# The command line and the commands as procedures

Status: **Decided on 2026-12-09 (the owner approved the design and its place in the order), not implemented.** It starts after [tests_as_code.md](../infrastructure/tests_as_code.md), in parallel with the round of performance. The library side is [terminal.md](terminal.md). The acceptance spec is the recording of [recordings.md](recordings.md): the work is done when the real command line, recorded, shows each of its scenes.

## Purpose

- **A command is a procedure.** `formula build`, `check`, `test`, `run`, `ir`, `measure`, `docs`, `fmt`, `upgrade`, `completion` and `report` are procedures with a typed record of options and a typed result. A program calls them with no command line: Modus, which has no processes and no `argv`, the language provider, and build programs.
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

- **Each scene of [recordings.md](recordings.md) is a requirement.** The bullets below state them; the text of each scene there is the exact form.
- **`formula --help`** lists the commands in four groups (Build, Test, Inspect, Tools), then only the global flags, each with its default, then the line `Run formula <command> --help for the flags of a command.`
- **`formula <command> --help`** lists the flags of that command only, in groups (for `build`: Output, Target, Optimization, Modules), each with its default; then an Examples section. The groups come from the `group` of the notes; the examples from a note on the record of the command.
- **The closest name** answers an unknown command, an unknown flag of a command and an unknown value of a flag: `help: did you mean …?`. An unknown flag adds `note: formula <command> --help lists each flag`; an unknown value adds a note that lists the values.
- **A name in a message is data, not text between backticks.** A message holds its names, flags and values as marked parts. A terminal shows each part in its style (the accent, the flag style, the number style) with no backticks; plain text writes the same characters with no escape sequence; JSON writes the part between backticks, as Markdown. A test names a message in the form of JSON.
- **The head of a diagnostic keeps its form** ([diagnostics.md](diagnostics.md)): `path:line:column: error: message`, on one line, which editors and `grep` read. On a terminal, the lines below it get colors, the lines of the source around the place with their numbers and a gutter, a label under the span, and the `help:` and `note:` lines. A warning has the same form with `warning:`.
- **A build on a terminal** shows a live region: a header with the root, the mode, the target and the threads, with a spinner; then one bar for each phase (load, check, generate) with its count and, when the phase ends, its time.
- **A command ends with one line that says its result**: `✓ Built build/formula  5.7 MiB  in 0.32 s` and a line with the lines, the procedures and the lines per second; or `✗ 1 error, 1 warning in src/net  ·  check stopped after 63 ms`.
- **`formula test`** shows a header, then the files as they end (`✓` with the count of checks and the time, or `✗` with the count that failed), above a bar with the count, the time spent and the time left. It ends with the counts (failed, passed, known faults, files) and the total time, each failure in full (the badge `FAIL`, the file and the mode, the procedure, the value expected and the value got, the place), each known fault with its reason, and the slowest files.
- **`formula measure`** prints a table of the phases (the time, the share, a bar; the sub-phases indented and muted), then the slowest procedures.
- **`formula upgrade`** shows the two versions, a spinner while it finds the release, a download bar (the MiB done and in total, the rate, the time left), the check of the signature ([upgrade.md](upgrade.md)), the install, and the link to the changelog of the new version.
- **An internal compiler error is shown as one**: a box that says it is a fault of formula, the procedure, the construct, the line of the compiler that refused, and the command that writes a reduced case: `formula report <file>`.
- **`--format json`** writes the same events as one JSON object per line: `phase`, `progress`, `diagnostic` (with its place, its length, its labels and its suggestions with their replacement), `result`. Its fields are stable after 1.0.
- **Decoration needs a terminal.** With no terminal (a pipe, a file, CI), the plain reporter writes the same words as plain lines, one for each phase, then the result (scene 4 of [recordings.md](recordings.md)); the live region does not exist. On a terminal with `NO_COLOR` or `--color never`, the terminal reporter keeps its live region and its glyphs, with no color.

## Steps

1. The records of options and the procedures of `formula:commands`; `src/driver/main.fm` calls them. The behaviour stays the same.
2. `std:command_line` from records: scoped flags, help, the closest name, completion. `main.fm` loses its string compares.
3. The reporters: plain, JSON lines, recorder; the tests of the compiler read the recorder.
4. The terminal reporter on `std:term`: the live region, the summaries, the diagnostic frame, the box of an internal error.
5. `formula report` writes a reduced case of an internal error.
6. The warnings of the checker ([diagnostics.md](diagnostics.md), "Warnings").

Each step ends with the tests of its scenes ([recordings.md](recordings.md), "How a scene is checked"). The work ends with a recording of the real command line, compared with the cast scene by scene: a scene that differs is not done.
