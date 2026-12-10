# The trace of the compiler

Status: **Decided on 2026-12-10 (the owner: what the command line shows is a trace of the compiler, not a part of the command line), not implemented.** It replaces the events of [../features/command_line.md](../features/command_line.md), "Steps 3 and 4 as built", and the zones of `std:devenv/trace`.

## Purpose

- **The compiler says what it does while it does it.** A build starts; a phase runs; a file loads; a procedure is checked, lowered, optimized, generated; a diagnostic is found; a test file ends.
- **Each of these facts serves several readers.** A person at a terminal, a pipe, a tool that reads JSON lines, a Perfetto timeline, the language provider, the tests of the compiler and `formula measure` read the same facts.
- **One trace, many sinks.** Each reader is a sink of the trace. No reader decides what the compiler records, and no reader holds its own copy of the facts.

## Today

- **Two systems record the same facts.**
  - `src/events` holds records shaped for the reporters: `Measure_Row`, and a diagnostic that keeps the text already written for a person.
  - `std:devenv/trace` holds the timeline zones that `formula measure --trace` writes as Chrome Trace JSON, with the generation of each procedure.
- **Names follow the first reader.** `tests/command_line_events.fm` tests the events, not the command line.

## Decisions

- **A record is a fact, not a display.**
  - A span (a build, a phase, a file, a procedure, a test file) has a start, an end, a kind, and fields: counts, sizes, a path, a mode.
  - An event is an instant with its fields: a diagnostic, an internal error, a counter that moves.
  - A record holds data, never text written for one reader. A diagnostic holds its place, its span, its message and its notes as parts; each sink writes them its own way.
- **`std:trace`** holds the records, the clock and the interface of a sink, freestanding. `std:trace/chrome` writes Chrome Trace JSON; it replaces the writer of `std:devenv/trace`, which goes.
- **`src/trace/`** (the future `formula:trace`) holds the kinds of spans and events of the compiler and their fields.
- **The sinks:**
  - the terminal reporter, the plain lines and the JSON lines of `--format json`;
  - the Chrome trace of `--trace`;
  - the language provider;
  - the recorder of the tests of the compiler;
  - `formula measure`, which sums the spans into its table.
- **A sink names the kinds that it reads.** The compiler records the spans of each procedure only when a sink reads them (`measure`, `--trace`), so a build pays for no other kind. A kind that no sink reads costs one test of a mask.
- **The workers never wait.** Each worker records into its own buffer, a counter is an atomic that a sink reads when it draws, and the records that a result depends on (the diagnostics) come in the order of the source for any count of threads.
- **A name says what a thing is, not who reads it first:** `trace`, `span`, `event`, `sink`. `command_line` names only the parser of `argv` (`std:command_line`) and the commands that use it.
- Refused: **a stream for each reader**, as today. Two copies of the same facts drift apart.
- Refused: **text in the records.** A record that holds the line printed for a person cannot serve JSON, Perfetto or the language provider.

## Steps

1. `std:trace` and `std:trace/chrome` from `std:devenv/trace`, which goes. `src/trace/` with the kinds of the compiler. The compiler records into it. The reporters, the JSON lines, the recorder, the Chrome writer and `measure` become sinks. The output of each sink stays the same, byte for byte (the scenes of [../features/recordings.md](../features/recordings.md), the JSON events, the Chrome file), except names that move.
2. The names that follow a first reader go (`tests/command_line_events.fm` and any other).
3. The language provider reads the trace for its diagnostics.
