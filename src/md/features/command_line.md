# The command line and the commands as procedures

Status: **Decided on 2026-12-09 (the owner approved the design and its place in the order). Steps 1 and 2 are implemented** (section "Steps 1 and 2 as built"). It starts after [tests_as_code.md](../infrastructure/tests_as_code.md), in parallel with the round of performance. The library side is [terminal.md](terminal.md). The acceptance spec is the recording of [recordings.md](recordings.md): the work is done when the real command line, recorded, shows each of its scenes.

## Purpose

- **A command is a procedure.** `formula build`, `check`, `test`, `run`, `ir`, `measure`, `docs`, `fmt`, `upgrade`, `completion` and `report` are procedures with a typed record of options and a typed result. A program calls them with no command line: Modus, which has no processes and no `argv`, the language provider, and build programs.
- **The command line is a thin layer.** It turns `argv` into one call, and the reporter into what the person or the tool reads.
- **Each command has its own flags.** A flag that only `build` reads appears only in `formula build --help`.
- **The output is rich for a person and exact for a tool.** On a terminal: colors, a live region, tables. In a pipe or with `--format json`: one event per line, with no decoration.

## Before steps 1 and 2

Until 2026-12-10:

- `src/driver/main.fm` compared `argv` with string literals. One flat list of flags served every command; `--private` (docs only) and `--emit-obj` (build only) appeared in the help of each.
- `formula build --help` read `--help` as a path and failed.
- The flags of `measure` and `fmt` were written in the usage text by hand.
- `std:command_line` had a declarative parser (`Flag_Spec`, `Subcommand_Spec`, a help writer) that the compiler did not use.
- The commands were `command_*` procedures that read globals of the driver (`g_release_mode`, `g_thread_count`), so no program could call `build`.

Left for step 3, and done there: `formula test` printed `N of M test files pass`, and a build printed nothing on success.

## Decisions

### The commands

- **`formula:commands`** holds one procedure for each command:

  ```formula
  build :: proc(options: Build_Options, reporter: Reporter) -> Build_Result
  test  :: proc(options: Test_Options, reporter: Reporter) -> Test_Result
  ```

  A command reads no global. The options of the target (the system, the processor, the mode) are fields of its record.
- **A `Reporter` receives events as data**: a phase starts or ends, a counter moves (files read, procedures generated, tests done), a diagnostic, a result. Each event is a record; the reporter does not format.
- **These events are the trace of the compiler**, not a part of the command line ([../infrastructure/trace.md](../infrastructure/trace.md)): each reporter is one sink of the trace, as the Chrome trace of `--trace`, the language provider and `formula measure` are.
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

### Steps 1 and 2 as built

Decided on 2026-12-10 while building steps 1 and 2. Each point names what the design above left open, or where the language forced a choice.

- **`formula:commands` is `src/commands/`.** One procedure for each command: `build`, `check`, `run`, `test`, `ir`, `measure`, `docs`, `fmt`, `upgrade`, `completion`, and the commands for tools (`code`, `tokens`, `pins`, `lpf`). Each takes its record of options and a `Reporter`, and returns its result record. No command reads a global: the mode, the target, the processor and the threads are fields of its record. A command reserves its own work arena and reads the environment through `std:os`, so a program with no `argv` calls it.
- **The `Reporter` of step 1 holds what today's output needs**: the colors of the standard output and of the standard error, `quiet` and `verbose`. Step 3 adds the procedure that receives the events; the fields stay.
- **The records of options group their flags in sub-records.** A field whose type is a record and that has no note of the command line holds more flags of the same command: `Target_Options`, `Processor_Options` (`--cpu`, inside `Target_Options` for `build`, `check` and `measure`, alone for `run`, `test`, `ir` and `code`, which build for the host), `Optimization_Options`, `Module_Options` and `Schedule_Options` are written once and shared by the commands that compile, so one flag has one description. `settings_make` turns them into the settings of a compile, with the `Machine` of amd64 at the level of `--cpu` and the `Machine` of WASM; a program points at the one of its target ([../infrastructure/backends.md](../infrastructure/backends.md)).
- **The commands are the fields of a record of commands** (`formula:commands.Commands`). The name of the field is the name of the command, its type the record of its options, and its note `command_line.Command{group, summary, examples, hidden}` the rest. Refused: a note on the record of options itself, because `#for` reads the notes of fields and variants, not of a type.
- **The help text of a flag is a field of its note** (`Flag.help`), not its doc comment: the parser keeps no doc comment for a field, and `#for` gives none.
- **The default is the value of the field in the record that the program passes** to the parser: the language gives a field of a record no default value. Most defaults are the zero value (`auto`, `text`, `exe`, `baseline`). A default that the program computes at run time names itself in the note: `default_text = "host"`, `"all cores"`, `"from <root>"`.
- **The examples of a command are one string, a command a line**: a slice in a note cannot be lowered yet.
- **`#for` builds a table, and plain code reads it.** For each record, `#for #fields` writes one `Option` for each field (its long name, its note, its kind of value, the names of the values of an enumeration, its default) into a table at run time. The parser, the help, the closest name and the completion are loops over the tables. Only the write of a value into its typed field is a `#for` again.
- **The kinds of values**: `bool` (a switch), an enumeration (a choice: `X86_64_V3` gives `x86-64-v3`), `string`, `int`, `i64`, `u32`, `u64`, `[]string` and `[]command_line.Pair` (`name=value`; each use adds one). A `[]string` argument takes each argument that is left, and each word after `--`.
- **A flag of a command comes after the name of the command.** Before it, only the global flags, `--help` and `--version`. `formula --release build` fails with `note: the flags of a command come after its name`.
- **A name in both records is a compile-time error**, from an `#assert` in `std:command_line` that a `#for` over both records reaches: `#assert` in a body cannot read the descriptors of `#for`, but `#if` can, so `#if f.name == g.name { #assert(false, "…") }`. The error names the line of the library, and `#assert` now writes its message there (`#assert condition failed: a flag of a command has the name of a global flag`), so the person who broke the rule reads which rule. Its test, `tests/error_command_line_names.fm`, has its annotation on that line of the library, as tests as code asks of an error in another file.
- **The closest name** compares with the distance of [diagnostics.md](diagnostics.md) (`strings.name_distance`). The candidates of an unknown flag include each flag of the command and each value of a choice joined to its flag: `--emit-object` proposes `--emit obj`.
- **An unknown value reads `linux-amd46 is no value of --target`**, with the note `the values of --target are …`. Refused: the noun of the flag (`is no target`), which reads badly for most flags (`is no emit`).
- **The help layout**: one column of flags for the page, three spaces after its widest flag; the help text; the defaults in a column after the widest help text. The values of a choice with a value name stand in the column of the help, joined by ` · `, and wrap at the width of that column; a choice with no value name lists its values in the angle brackets, joined by `|`. Switches with no help text share one line at the end of their group. On a terminal: titles strong, commands in the accent, flags in the role `flag` (added to the theme), values in the role `number`, defaults muted.
- **The commands for tools are hidden**: `code`, `tokens`, `pins` and `lpf` serve the project tool, the site and the editors; the help and the completion do not list them, and the parser accepts them. `formula version`, `formula help` and `formula update` are gone: `--version` and `--help` stay.
- **`--format json` failed until the reporters of step 3**, which also changed `-q` and `-v` ("Steps 3 and 4 as built").
- **The build flags that the scenes do not show**: `--cache <auto|always|never|verify>` replaces `--cache`, `--no-cache` and `--cache-verify`; `--pins` and `--impure` are in Modules; `--test`, `--schedule-seed` and `--worker-code-bytes` are hidden: they serve the tests of the compiler. `--emit module` writes the Modus module, the only output of `--target modus`; `--emit ir` writes the IR of each procedure.
- **The seed builds `src/stage1/`.** `fm2` compiles no `#for` and no `#run` ([../infrastructure/bootstrap_seed.md](../infrastructure/bootstrap_seed.md)), and the command line of `src/driver` needs both (`std:command_line`, `std:term`). `src/stage1` is the smallest command line of `formula:commands`: `--threads N build <root> -o <path>` and the flags of the fixed points (`--release`, `--cache never`, `--collection`). `stage1` builds `stage2` from `src/driver`; the fixed points do not change.

### Steps 3 and 4 as built

Decided on 2026-12-10 while building steps 3 and 4.

- **The events are `src/events/`, the reporters `src/reporter/`.** An event is a record of the union `events.Event`: the start of a build or a check, the start and the end of a phase (its count and its time), a diagnostic, an internal error, the end of a build or a check, the start of a run of tests, the start and the end of one test file, the end of the run, and the measures of `formula measure`. `src/events` holds data only, so `formula:commands` and the bootstrap seed (`fm2` compiles `src/stage1`) read it with no reporter. The `Reporter` of `formula:commands` gains a procedure and its data; a command calls `commands.report(reporter, event)`. With no procedure, as in `src/stage1`, only the text of a failure goes to the standard error, as before. `src/reporter` holds the three forms on `std:term` (plain, terminal, JSON); the recorder of the tests is the JSON form with a writer of the test (`reporter.make_for_writer`). A test imports both folders by their path (`../src/events`), as the compiler is no collection yet.
- **Which reporter.** `--format json` gives JSON lines on the standard output. Else the terminal form when the standard output and the standard error are both terminals; else the plain form. Reason: a pipe of the standard output (`formula build x | cat`, scene 4) means that a program reads the run. The terminal form draws everything on the standard error, the stream of its live region. The plain form writes its lines (the phases, the result, the run of tests, the table of `measure`) on the standard output, and the diagnostics, the internal errors and the count line of a failure on the standard error, where they were. `-q` drops each line of a success, as it dropped the summary of a run that passes; `-v` changes nothing yet.
- **Only `build` and `check` report phases**, not `run`, `ir` or a build script with `--impure`: their standard output is the output of a program. `run` and `measure` report their diagnostics, so a terminal shows them in frames.
- **The counters move at the end of a phase in this step.** The bar of the phase that runs shows 0 done of its total (the live frame of scene 4): `generate` knows its total, the procedures that the check checked; `load` and `check` do not, and show 0. A counter that the workers raise inside a phase needs a counter in the checker and in the code generator, left for later.
- **A diagnostic is a record of the checker** (`Program.diagnostics`): its severity, its file, its offset and its length, its line and its column, its message, and the bytes of its text in `Program.error_output`. An internal error is a record of the code generator (`Program.refusals`): the procedure, the place and the construct that the lowering refused, the line of the compiler that refused it, and its line of text, which now goes into `error_output` instead of straight to the standard error. `commands.report_errors` turns both lists into events in the order of their text; the text of each event runs to the start of the next one, so no line of `error_output` is lost. The plain form writes that text, the text of before; the terminal form draws the frame of `std:term/widgets` or the box of scene 10 from the record; JSON writes the record.
- **The frame of a diagnostic shows the two lines before its place and its line, none after it**, each tab as four spaces, as an editor shows Formula code (scene 5); the column of the marker follows. The checker gives no note and no suggestion yet, so the frame has no `help:` line and the JSON no `help`; each event carries a severity for the warnings of step 6.
- **An internal error is shown as one**: the box names `formula report <root>`, which step 5 writes. No count line follows a box when the build has no error of the program. No construct that the lowering refuses is known today (`formula code` over each folder of `library/` refuses none), so scene 10 is checked by its test of the screen model only.
- **`formula test` runs each test program with its standard output and its standard error in one file**, within the bound of 120 s (`os.process_start`), so no program writes into the live region; `FORMULA_TEST_BIN` reaches it as a variable of its environment. The runner reads the summary line `PASS p FAIL f TOTAL t` of `std:testing` (the harness is no longer quiet) and its `known fault:` lines; what the runner and a program that failed wrote is the failure in full. The checks of a file are its annotations, or its IR patterns and its `@(test)` procedures. A file passes, fails, is a known fault (it passes, and its annotations or its tests name a fault), or is skipped (its build tags exclude this system). The files still run one after the other.
- **The forms of a run of tests**: a header, a line for each file as it ends (the name in a column as wide as the longest name), the counts and the time, each failure under the badge `FAIL` with its file and its mode, each known fault with its reasons and `→ ROADMAP.md`, and the three slowest files. A failed check of `std:testing`, `FAIL name: message (file:line)`, is shown as the procedure and its message, then `at` its place (scene 6). The plain form is the same text with no escape sequence and no region.
- **`formula measure`** reports load, check and generate, the parts of the generation summed over the procedures (lower, optimize in release, allocate, select), the lines, and the three slowest procedures; the table of scene 7 shows them, in a pipe with no escape sequence. Its lines of `name: N us, N lines per second` are gone.
- **The plain forms.** A build: `Building <root> (<mode>, <target>, <N> threads)`, `<phase>: <count> <unit> in <time>` for each phase, `Built <path> (<size>) in <time>`; a check: `Checking …` and `Checked <root> in <time>`; a failure: the diagnostics, then `<N> error(s) in <root>: <phase> stopped after <time>`. Times: a phase in milliseconds (`58 ms`), a command in seconds (`0.32 s`), a run of tests on a clock (`0:27`).
- **The count of lines** of `160,501 lines · … · 498 k lines/s` is counted only when the reporter shows it (`Reporter.count_lines`, the terminal form), so a build in a pipe does not pay it.
- **JSON on a terminal takes colors** (keys in the flag role, strings in the color of warnings, numbers in the number role, brackets muted), as scene 9 shows; a pipe gets none. A start writes no JSON line: the end of each part carries its facts.
- Refused: **the diagnostics parsed back from the text of the checker** (as `std:testing/annotations` reads them). The text is a form of the record; a second parser of it would drift.
## Steps

1. **Done**: the records of options and the procedures of `formula:commands`; `src/driver/main.fm` calls them. The behaviour stays the same.
2. **Done**: `std:command_line` from records: scoped flags, help, the closest name, completion. `main.fm` loses its string compares.
3. **Done**: the reporters: plain, JSON lines, recorder; the tests of the compiler read the recorder.
4. **Done**: the terminal reporter on `std:term`: the live region, the summaries, the diagnostic frame, the box of an internal error.
5. `formula report` writes a reduced case of an internal error.
6. The warnings of the checker ([diagnostics.md](diagnostics.md), "Warnings").

Each step ends with the tests of its scenes ([recordings.md](recordings.md), "How a scene is checked"). The work ends with a recording of the real command line, compared with the cast scene by scene: a scene that differs is not done.
