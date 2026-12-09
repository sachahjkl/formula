# std:term: styled output, widgets and a live region

Status: **Decided on 2026-12-09 (the owner approved the design), not implemented.** It starts with the terminal reporter of [command_line.md](command_line.md). It follows the libraries of Charm (lipgloss, bubbles, bubbletea) in its parts, in the form of this library.

## Purpose

- **Rich output is a library, not a part of each program.** The compiler, `formulatool` and each tool of the user get the same styles, widgets and terminal handling.
- **A widget is a pure procedure.** It turns its state into text. A test compares the text; it needs no terminal.
- **The output degrades and stays readable.** No color, 16 colors, 256 or 24 bits, a narrow or a wide terminal, a pipe: each gets the same words.

## Decisions

### The layers

| Module | Contents | Needs the system |
|---|---|---|
| `std:term/style` | Colors, bold, dim, italic, underline, borders, padding, alignment, the join of blocks side by side or one under the other, the display width of a string | No |
| `std:term/widgets` | Spinner, progress bar, several bars at once, table, tree, key and value lines, the frame of a diagnostic, a diff, prompts | No |
| `std:term` | The capabilities of the output, its width, raw input, the live region | Yes, through `std:os` |
| `std:term/app` (later) | The loop of an interactive program: model, update, view | Yes |

- **The freestanding layers** (`style`, `widgets`) take a `Capabilities` record and write to an `io.Writer`. They run in `#run`, on Modus and in tests.

### Capabilities

- **`std:term` detects them once**: a terminal or not; the colors (none, 16, 256, 24 bits) from `COLORTERM` and `TERM`; `NO_COLOR` and `CLICOLOR_FORCE`; the width (`TIOCGWINSZ` on Linux, `GetConsoleScreenBufferInfo` on Windows) and its changes; the VT mode of the Windows console, which it turns on.
- **A style names its colors in 24 bits.** The output lowers each color to the capability of the terminal, to the closest one of the palette. A style can also name a color for a light and for a dark background.

### Text

- **The width of a string is its width on the screen**, not its count of bytes: a wide East Asian character takes two columns, a combining mark none, an emoji two. The tables come from Unicode, generated at compile time.
- **A style never cuts inside an escape sequence or a character.** A line too long for its width wraps at a space or is cut with `…`, as the widget asks.

### The live region

- **One region at the bottom of the terminal** holds what changes: spinners, bars, the lines of the jobs in progress. Lines that are final (a result, a diagnostic) go above it and stay.
- **It redraws only the lines that changed**, inside a synchronized update (mode 2026 of the terminal), at most 30 times a second, from its own thread.
- **It writes to the standard error, and only on a terminal.** The standard output keeps the results, so `formula ir file.fm > out.txt` holds only the IR.
- **A program never waits on it.** The workers write counters; the region reads them when it draws.

### Widgets

- **Spinner**: frames and a period; the region advances it, not the caller.
- **Progress bar**: done and total, the rate, the time left from a moving average. With an unknown total, it shows the count and the rate.
- **Table**: columns with a width, an alignment and a way to cut; numbers aligned on their right.
- **Frame of a diagnostic**: the head of [diagnostics.md](diagnostics.md), the lines of the source around the place, a label under each span, the `help:` and `note:` lines.
- **Diff**: lines removed and added, with the words that changed marked.
- **Prompts**: confirm, choose one of a list, read a line. Each needs a terminal; with none, the program gets an error, not a blocked read.

## Refused

- **Escape sequences written by hand in each program.** Each one handles the capabilities, the width and Windows again, and each gets one of them wrong.
- **A widget that writes to the terminal itself.** It could not be tested, and two widgets would fight over the cursor.
- **The `terminfo` database.** The terminals of today all speak the VT sequences that this library uses; `terminfo` adds a parser and files for no gain.
