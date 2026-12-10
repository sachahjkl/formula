# std:term: styled output, widgets and a live region

Status: **Decided on 2026-12-09 (the owner approved the design). Steps 1 and 2 are implemented: `std:term/style`, `std:term/widgets` (all the widgets but the prompts), `std:term/screen`, the capabilities and the live region of `std:term`, and the showcase in `examples/term_demo`, which `tests/stdlib_term_showcase.fm` draws into the screen model.** Left: the prompts, raw input and `std:term/app` (section "Steps"). The acceptance spec is the showcase of [recordings.md](recordings.md): `examples/term_demo` is done when its recording shows the showcase. It starts with the terminal reporter of [command_line.md](command_line.md). It follows the libraries of Charm (lipgloss, bubbles, bubbletea) in its parts, in the form of this library.

## Purpose

- **Rich output is a library, not a part of each program.** The compiler, `formulatool` and each tool of the user get the same styles, widgets and terminal handling.
- **A widget is a pure procedure.** It turns its state into text. A test compares the text; it needs no terminal.
- **The output degrades and stays readable.** No color, 16 colors, 256 or 24 bits, a narrow or a wide terminal, a pipe: each gets the same characters and the same lines. Only the escape sequences go, and in a pipe the live region; nothing is lowered to ASCII.

## Decisions

### The layers

| Module | Contents | Needs the system |
|---|---|---|
| `std:term/style` | Colors, bold, dim, italic, underline, borders, padding, alignment, the join of blocks side by side or one under the other, the display width of a string | No |
| `std:term/widgets` | Spinner, progress bar, several bars at once, table, tree, key and value lines, the frame of a diagnostic, a diff, a box with a title, prompts | No |
| `std:term/screen` | A model of a terminal for tests: a grid of cells that applies the sequences that this library writes | No |
| `std:term` | The capabilities of the output, its width, raw input, the live region | Yes, through `std:os` |
| `std:term/app` (later) | The loop of an interactive program: model, update, view | Yes |

- **The freestanding layers** (`style`, `widgets`) take a `Capabilities` record and write to an `io.Writer`. They run in `#run`, on Modus and in tests.
- **`Capabilities` is a record of `std:term/style`**, because the freestanding layers take it; `std:term.Capabilities` names the same type. Its zero value is a pipe: no color, no escape sequence, no width limit.
- **`terminal` in `Capabilities` means a terminal that reads VT sequences.** The attributes (bold, underline) need a terminal or colors that `CLICOLOR_FORCE` forces into a pipe; a pipe gets no escape sequence at all. A dumb terminal and an old console of Windows that refuses the VT mode count as no terminal.

### Capabilities

- **`std:term` detects them once**: a terminal or not; the colors (none, 16, 256, 24 bits) from `COLORTERM` and `TERM`; `NO_COLOR` and `CLICOLOR_FORCE`; the width (`TIOCGWINSZ` on Linux, `GetConsoleScreenBufferInfo` on Windows) and its changes; the VT mode of the Windows console, which it turns on.
- **The order of the rules**: `NO_COLOR` wins; then `CLICOLOR_FORCE` (any text but `0`) turns colors on, even in a pipe; then a pipe or `TERM=dumb` gets none; then `COLORTERM=truecolor` or `24bit` and `TERM=*-direct` give 24 bits, `TERM=*256color*` 256; a console of Windows with no `TERM` gives 24 bits; else 16. `capabilities_from` holds these rules with no system call, so a test gives it the facts.
- **The background** comes from `COLORFGBG` (its last field names the palette index of the background); dark when it says nothing.
- **The width follows its changes without a signal handler.** The live region reads the width at each tick (one `ioctl` on its own thread), so a resize shows at the next frame. A width of 0 means unknown and sets no limit.
- **A style names its colors in 24 bits.** The output lowers each color to the capability of the terminal, to the closest one of the palette. A style can also name a color for a light and for a dark background (`adaptive`).
- **"Closest" reads the color in OKLab.** For 256 colors: the closest point of the 6x6x6 cube on each channel or the closest grey of the ramp, whichever is nearer in OKLab; the first 16 colors follow the theme of the terminal and are no target. For 16 colors: a grey by lightness when the chroma is low, else the primary of the closest OKLCH hue, bright when the color is light.

### Text

- **The width of a string is its width on the screen**, not its count of bytes: a wide East Asian character takes two columns, a combining mark none, an emoji two. The tables come from Unicode, generated at compile time.
- **The data is `library/term/style/unicode_width.txt`**: the lines of `EastAsianWidth.txt` with the property W or F and of `DerivedGeneralCategory.txt` with Mn, Me or Cf, from Unicode 17.0.0. `formulatool unicode_width <folder>` writes it from a folder of the Unicode Character Database. A `#run` reads it with `#load`, sorts and merges the ranges (123 of width 2, 376 of width 0, 4.5 KiB), and a lookup is a binary search.
- **The width counts each code point alone**, as the `wcwidth` of most terminals: a sequence of emoji joined by U+200D counts each emoji. The medial vowels and final consonants of Hangul take no column; a control character none; an escape sequence none; a tab goes to the next multiple of 8 from the start of its line.
- **A style never cuts inside an escape sequence or a character.** A line too long for its width wraps at a space or is cut with `…`, as the widget asks. A renderer reads text by units (a code point or a whole sequence), and a combining mark stays with the character before it.
- **A span that a wrap splits keeps its look.** The block writes the SGR sequences still open at the end of a line again at the start of the next. After a reset inside the text, it writes the sequence of its own style again, so the background of a block goes on after an inner span.

### Styles

- **A style is a record literal**: `Style{foreground = rgb(0x7AA2F7), attributes = {.Bold}, padding = {0, 1, 0, 1}}` names only what it changes; the zero value is plain text.
- **Two forms of output.** `span` writes the colors and attributes only, for one part of a line. `render` writes a block: each line wrapped or cut to the width, aligned and padded to one width, inside the padding, the border and the margins. The builder form, `Builder`, composes a line from spans under one set of capabilities.
- **A block has no newline after its last line**, and each widget writes a block, so blocks join (`join_horizontal`, `join_vertical`) and the caller adds the newline.

### The live region

- **One region at the bottom of the terminal** holds what changes: spinners, bars, the lines of the jobs in progress. Lines that are final (a result, a diagnostic) go above it and stay.
- **It redraws only the lines that changed**, inside a synchronized update (mode 2026 of the terminal), at most 30 times a second, from its own thread.
- **The program chooses the stream of the region** (`stream` in its options), and the region draws only when that stream is a terminal. The standard error is the default: the standard output keeps the results, so `formula ir file.fm > out.txt` holds only the IR. A program whose result is the region, as `examples/term_demo`, chooses the standard output, so a pipe of its output gets the lines that the region keeps. The region detects the capabilities of the stream it draws on and reads its width at each tick. A test gives a writer and its capabilities instead (`writer`, `capabilities`).
- **A program never waits on it.** The workers write counters; the region reads them when it draws.
- **The caller gives a render procedure and its data.** The region calls it on each tick with the time since its start and the capabilities of now; the procedure writes the lines from the counters. The spinners take the time from it.
- **The cursor rests on the last line of the region.** An update moves up to the first line that changed, rewrites each changed line (`\r`, erase the line, the text), moves down over the lines that stay, adds new lines with a newline, and clears the lines that the frame no longer has. The whole update is one write.
- **Each line is cut one column short of the width.** A line that wraps would make the count of lines on the screen wrong, and some consoles wrap at the last column at once.
- **`region_print` writes final lines above**: it clears the region, writes the text, and draws the region again below it. With no terminal, it writes the text as it is.
- **A pipe gets the lines that a terminal keeps.** With no terminal, `region_stop` with `Keep` calls the render procedure once and writes its lines as they are; with `Clear`, it writes nothing. So a program that keeps its jobs in the region writes the same lines to a pipe, with no escape sequence and no live frame.
- **A header stays on top.** A header with a spinner is the first line of the region and stays its first line from start to end. A header with no spinner is a final line, written before the region starts. Either way, no line goes above it: the lines of the jobs that end go under it. So a program whose header has a spinner keeps the lines of its jobs in the region and does not call `region_print`: that line would go above the header.
- **Several jobs at once**: each job has its line in the region, with its own style of spinner and its bar (`widgets.job_line`). A job that ends keeps its line, with `done` and its time, until the region stops; the others go on.
- **`region_stop` ends it**: a last frame, then the lines stay (`Keep`) or go (`Clear`), and the cursor shows again.
- **A test drives it by hand.** `manual` in the options starts no thread; the test calls `region_tick` with a time of its choice and compares the bytes that a fake terminal (a writer) got.

### The screen model

- **`std:term/screen` is a terminal in memory.** It holds a grid of cells (a character, its width, its style) and a cursor, and it applies the bytes that this library writes: text, `\r`, `\n`, a tab, erase a line (`ESC [ 2 K`), erase below (`ESC [ J`), the cursor up and down, show and hide (mode 25), SGR, and the marks of a synchronized update (mode 2026).
- **It behaves as a terminal on a TTY.** `\n` goes to the start of the next line, as the `onlcr` of a TTY does. The cursor waits after the last column, so a line of the exact width does not wrap until the next character. A wide character takes two cells; a character over one half of it empties the other half; a combining mark joins the cell before it. With a height, the rows above it scroll away and the cursor cannot go up to them, as on a real screen; with no height, the rows only grow.
- **A test compares screens, not bytes.** It writes the output into the model and compares the text of the grid (and, where it matters, the style of a cell) with the screen that [recordings.md](recordings.md) gives. A change that writes other bytes for the same screen does not break it. The text drops the spaces at the end of a row, as the replay of a recording does.
- **A sequence that the model does not know is a failure of the test.** The model is the list of what this library may write: an unknown sequence, an unknown control byte or an update that does not pair (a start inside an update, an end with no start) makes the write fail, and `screen_fault` names it.
- Reason: the live region is the hard part to test. Its faults (a header that moves, a line that stays) are faults of the screen, which a comparison of bytes reads badly.
### Widgets

- **Spinner**: frames and a period; the region advances it, not the caller. Each code point of the frames is one frame.
- **Job line**: the line of one job of several: its spinner in its own color while it runs, its label padded to the widest label, a bar of blocks and its share (`⣷ wasi-wasm64p32  █████████████████▍············  58%`); once it ends, `✓`, a full bar in the success color, `done` and its time.
- **Progress bar**: done and total, the rate, the time left from a moving average. With an unknown total, it shows the count and the rate. The average (`Rate_Average`) weighs each sample by its time against a window of one second; the caller feeds it at each tick. Two sets of glyphs: a line (`━` and a half cell) and blocks (eighths of a cell, and `·` for the empty part). With no color, the empty part of a line is faint (the attribute `dim`), and in a pipe it keeps its glyph: no character changes.
- **Table**: columns with a width, an alignment, a way to cut and a style for their cells (the role of their values: a number, a success); numbers aligned on their right. A column aligns on the right on its own when each of its cells reads as a number ("1,604", "52.9 ms", "13 %"). When the terminal is narrower than the table, the widest columns with no fixed width narrow, and their cells wrap or are cut.
- **Frame of a diagnostic**: the head of [diagnostics.md](diagnostics.md), the lines of the source around the place, a label under each span, the `help:` and `note:` lines. The head is `path:line:column: error: message`, as the compiler writes it today. The notes keep the form of [diagnostics.md](diagnostics.md), as the compiler writes them: four spaces, `help:`, `note:` or `expected:`, then the text; a terminal adds only the color of the label (`help:` in the help style, `note:` and `expected:` strong). The marker is `^` under the first character and `~` under the rest; a tab of the source stays a tab under it and a wide character takes two marks. Several spans on one line share one marker line; the message of the last one follows its marker, each other one gets a line of its own with `└` under its span and `│` under the spans to its left. A secondary span takes the help style. Lines far from each span give way to one `·`.
- **Diff**: lines removed and added, with the words that changed marked. The lines come from the longest common subsequence, after the common start and end; a removed line and the added line at its place compare their words. With colors a changed word keeps the color of its line on a background of its own: dark red for a removed word (the role `removed_background`), dark green for an added one (`added_background`), as the showcase shows. On a terminal with no color a background shows nothing, so the changed words are bold and underlined. With no escape sequence the line stays as it is, with no line added.
- **Box**: a border with a title in its top line, around a body that wraps to its width (the box of an internal error of [command_line.md](command_line.md)). A box takes the width of its widest line and of its title, up to the width that the caller gives; it wraps only past that width, and a wrap never leaves one character alone on a line when a space or a wider box can avoid it.
- **Spinner styles**: a set of frames for each style (braille of 6 dots, braille of 8 dots, quarter circles, quadrants: `SPINNER_BRAILLE_SIX`, `SPINNER_BRAILLE_EIGHT`, `SPINNER_QUARTER_CIRCLES`, `SPINNER_QUADRANTS`, and the four in `SPINNER_STYLES`), so the jobs of one region can differ. No spinner is ASCII: a pipe shows no spinner at all.
- **Prompts**: confirm, choose one of a list, read a line. Each needs a terminal; with none, the program gets an error, not a blocked read.
- **A theme gives the styles by role** (accent, muted, strong, number, path, success, warning, error, help, flag (the flags of a command line, added for scene 3 of [recordings.md](recordings.md)), track, and the backgrounds of the changed words of a diff, removed_background and added_background). `THEME` holds the colors of Tokyo Night on a dark background and of Tokyo Night Day on a light one.

## Steps

1. **Done**: `std:term/style`, `std:term/widgets` without the prompts, the capabilities and the live region of `std:term`, `examples/term_demo`.
2. **Done: the showcase** of [recordings.md](recordings.md): the screen model; one style lowered side by side; the four borders with padding; a table with wide characters; a tree beside key and value lines; several jobs in the region; the header that stays on top; the width of a box; the same characters in a pipe. `examples/term_demo` prints the whole showcase from `examples/term_demo/showcase`, and `tests/stdlib_term_showcase.fm` draws each part into the screen model.
3. Raw input and the prompts; the cursor shown again when the program stops on a signal (today, only `region_stop` shows it).
4. The terminal reporter of the compiler ([command_line.md](command_line.md), step 4).
5. `std:term/app`: the loop of an interactive program.
6. Later, if a terminal of the users needs it: the width of a grapheme cluster (mode 2027) and the background from the terminal (OSC 11) instead of `COLORFGBG`.

## Refused

- **Escape sequences written by hand in each program.** Each one handles the capabilities, the width and Windows again, and each gets one of them wrong.
- **A widget that writes to the terminal itself.** It could not be tested, and two widgets would fight over the cursor.
- **The `terminfo` database.** The terminals of today all speak the VT sequences that this library uses; `terminfo` adds a parser and files for no gain.
- **The 16 colors by the plain distance of RGB.** It sends each pastel color of a theme to a grey: an error and a success look the same.
- **A handler of `SIGWINCH` for the width.** A handler is global state of the process; the region reads the width at each tick for the cost of one `ioctl`.
- **A form for pipes.** ASCII borders, another glyph for the empty part of a bar, a line of `^` under a diff: a pipe gets the characters and the lines of the terminal, so a log reads as the screen did.
- **A table of widths written by hand.** It drifts from Unicode; the data file comes from the database by one command.
