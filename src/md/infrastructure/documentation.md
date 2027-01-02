# Documentation and reference generation

## Purpose

The root README keeps the introduction and instructions in plain Markdown.
Only the facts between the two markers come from the tool. They come from the same
module discovery and published measurements as the reference and the site.
The check compares bytes without running a benchmark or reading the host clock.
This keeps a release snapshot reproducible even when the checkout has moved on.

The same README and structured source guide ship in both [release archives](bootstrap.md).
Check local links from an extracted archive. A checkout can hide missing images, tests and examples.
Link the home page to the Apple Silicon section in the guide. Keep the development build separate from the published downloads.
Scope the default Nix package to Linux x86-64. Send Apple Silicon users to the archive instructions and use the extracted compiler in the guide.
Only the development archive includes the native tests, debug compiler and revision file.
Use the [Darwin guide](../../../docs/darwin.md) for the verification steps that need those files.
Keep compiler installation separate from source migration in the guide.
An interrupted upgrade can leave a reservation. Tell the reader how to protect the saved files before retrying.

The documentation system turns compiler facts and plain `//` comments into a static HTML reference site and verifies that every documented example and symbol link stays true. The compiler is the single source of truth: no second parser reads `.fm` files.

## Doc comments

The standard library audit uses the public JSON and the same example list that the verifier runs. Count top-level declarations, blank comments and runnable Formula blocks per import path. Exclude compiler modules and built-ins. Write `build/test/docs/stdlib.tsv` before enforcing coverage limits so it is available when the check fails. The counts do not measure the accuracy of a comment or the behavior an example covers.

Require a comment for every public declaration and a runnable example in every standard library module.
Check each module separately. Extra examples in one module cannot compensate for a missing example elsewhere.
Keep only higher example counts in `tools/formulatool/src/commands/docs_coverage.fm`. No table entry can exempt a declaration.

Each source block has one owner. A module comment cannot also document the first declaration
or supply a second copy of its example. Keep the chosen file and source position to distinguish
this case from two authors using the same words at different positions.
Check ownership on each target. A platform file can become the first source with a comment
when build tags remove other files. Keep the shared `std:os` overview in `doc.fm` so it
takes precedence over the first operation. The Direct3D 12 drivers share one example
in `doc.fm` so selecting the Windows driver cannot hide the example.
Keep the `std:sys/darwin` overview and deployment version example in `doc.fm` too.
The site and coverage check select Darwin for `std:sys/darwin`, `std:sys/darwin/metal`
and `std:render/metal` so a Linux host includes their native declarations.
Keep the examples runnable on the host. The renderer example checks the unsupported backend on other systems.
Check the generated guide link to the renderer and check that its reference describes the GPU wait.

In `std:sys/allocators`, `defaults.fm` shows the initial context on Linux and Windows.
When the target omits those defaults, `memory.fm` supplies a separate overview and example.
The example accepts allocation failure and releases the whole returned slice on success.
Modus rounds allocations up to pages. Targets without a memory service always fail the request.
Check references and examples in documented fields, enum members and union variants too.
Match a checked struct field to its written field by file and name token. A field created by
`#insert` cannot take a comment from a written field. Aliases do not repeat field comments.
A grouped field declaration gives its comment to the first name only. Read leading comments
above the field's prefixes, including `using` and attributes.
The declaration count still measures public top-level declarations. Keep each comment with its
label and module in one record. If allocation fails, stop before checking incomplete records.
The Markdown reader must return an allocation failure even if it already found some examples.

Use the declaration span and the parser's tokens to bound a signature. Only tokens can introduce
constraints or references. A quoted brace, a comment or a default string that contains a parenthesis
cannot change the signature boundary. Publish qualified names without intervening comments or spaces.

Reject duplicate entries and entries for unknown modules. When Modus is unavailable, skip only modules that require it.
Check these modules in the full suite with Modus staged. The Windows docs check runs the guide only.

- **Declaration comments.** A doc comment is a contiguous run of `//` lines directly above a top-level declaration, a `struct` field, an `enum` member, or a `union` variant.
- **Separation by blank line.** An empty line breaks the run, so copyright headers or section banners separated by a blank line do not attach to the declaration below.
- **Trailing single-line comments.** When a `struct` field, `enum` member, or constant has no leading doc comment block, a trailing `//` comment on the same line attaches as its doc comment.
- **Completeness and order.** Keep all lines of each documentation and attribute block. Emit each reference once, in order of first appearance, with procedure group members first.
- **Module doc comment.** Put a run of `//` lines or a Markdown block comment after `#module name`, before imports and declarations. The first paragraph supplies the summary. Prefer `doc.fm`, then the file named after the module. The CLI and the language provider use the same selection.
- **Check the exported summary.** Each standard library module needs a nonempty summary in `formula docs`. Check the JSON in `docs-verify`: a source scan can see a comment that an earlier import hides from readers and from the example runner.
- **Keep the module category from discovery.** An absolute `--root` changes the path in the JSON. It must not turn compiler implementation comments into public API references.
- **No Javadoc tags.** Do not use `@param`, `@return`, or XML tags. Write plain technical prose and refer to parameters by name in backticks.

## Cross-references and runnable examples

- **Backticked symbol references.** Inside doc comments, `` `Name` `` or `` `mod.Name` `` resolves against the symbols of the current module and all documented modules. Resolved references render as clickable links with hover tooltips showing the target signature and first doc sentence.
- **Runnable example blocks.** A fenced ```` ```formula ```` block inside a doc comment is a runnable example. Each example must compile and run under `formula` (returning `0` or passing `#assert` / `assert` checks). The project tool extracts and runs every example during verification so examples cannot drift from the language or libraries.

The docs check extracts each `<pre class="formula"><code>` program from the guide HTML with the site highlighter's decoder. It runs standalone programs, checks their exit status, and runs the test examples with `formula test`. It supplies local files for the build and module examples and selects the foreign library check for the host. A failed check gives the source location of the block.

The site generator also colors explicitly marked code in hand-written pages.
Use `<pre><code class="language-formula">` for Formula excerpts that the docs check does not run.
Both Formula forms use the same lexer. Use `<pre><code class="language-sh">` for shell examples.
The shell lexer marks command words, options, variables, strings, operators, and comments without executing code.
It preserves the text, including line continuations and a literal `#` inside a word.
The generator decodes and escapes the code once and leaves unmarked blocks and blocks with inline markup alone.
If highlighting fails, generation reports the page. The docs check also looks for shell tokens in the generated guide.

## Compiler commands (`src/commands/docs.fm`)

Every public `base:` declaration needs a signature and a comment. The checker adds
`base:compiler.HAS_SIMD` without a syntax node. Emit the synthetic constant at its
position in the symbol list, using its checked value. It reports compiler support
for SIMD. It cannot certify which instructions the running CPU supports.

For conditional declarations such as `std:sys/c.wchar_t`, put the comment inside
each branch. Only the selected declaration owns the comment.

- **`formula docs [--private] <folder_or_file|base:builtin|base:intrinsics|base:compiler>`** runs the real front end (`Source`, `Program`, `Types`, with `check_only = true`) and writes deterministic JSON to stdout:
  - `module`: module name, source path, module doc comment, and ordered list of files.
  - `declarations`: ordered list of public declarations (or all declarations with `--private`), in source file and declaration order. Never walks a hash table.
  - Each declaration gives `name`, `kind` (`proc`, `struct`, `enum`, `union`, `bit_set`, `distinct`, `type`, `const`, `var`, `proc_group`, `builtin`), `file`, `line`, `signature` (raw source signature text), `doc`, `attributes`, `interfaces` (`$T/interface S` constraints), `where` clauses, and `refs` (referenced type/symbol names inside its signature for cross-references and reverse references).
  - `struct` declarations add compiler-computed `size`, `align`, and `fields` (`name`, `type`, `offset`, `size`, `using`, `doc`).
  - `enum` declarations add `backing` and `members` (`name`, `value`, `doc`).
  - `union` declarations add `size`, `align`, and `variants` (`type`, `doc`).
  - `proc` declarations add `call_form`, `params` (`name`, `type`, `default`), and `results` (`name`, `type`).
- **`formula tokens <file>`** shares `std:lang/highlight` with Source and Build. All three use the lexer to find comments in token gaps. A `#+` line ends at the next newline or end of file. Comment markers inside that line have no effect. Report complete byte spans without splitting UTF-8 characters. The deterministic JSON (`{"tokens":[{"k":"kw","s":0,"e":6},...]}`) uses `kw`, `dir`, `ty`, `fn`, `lit`, `str`, `op`, `cm`, `ident` and `punct`.
- **Determinism.** A build gives the same bytes for the same inputs: `formula docs` and `formula tokens` do not depend on the schedule or the thread count.

## Static site and reference generator (`tools/formulatool/src/commands/site_cmd.fm`, `tools/formulatool/src/commands/docs_cmd.fm`)

- Stage the pinned Modus sources before the GitHub Pages build. A clean checkout lacks `build/modus`, even inside the Nix shell.
  Without that collection, local discovery skips `std:binary/elf/wrapper`. Publishing that subset leaves a gap in the standard library reference.
- `./build/formulatool site` generates `build/site/ref/` from `formula docs`, copies static assets (`style.css`, `hints.js`, `nav.js`, `og.png`, `SKILL.md`, `logo.svg`, `wordmark.svg`), frames hand-written pages (`index.html`, `guide/`, `benchmarks/`, `notes/`, `sources/`) in a shared HTML layout, writes the changelog page and its feed ("The changelog page"), and emits `build/site/search-index.json`, `sitemap.xml` and `robots.txt`.
- **Two layouts, one archival paper identity (`site/style.css`):**
  - **Presentation layout (`.layout-presentation`):** single-column `.page` for the home page (`index.html`), with the sticky top bar (`.bar`), site-wide search, and consistent footer (`.foot`). Its download section also shows what the newest version changed ("The changelog page"), and its player plays `site/demo.cast`, a recording of the real compiler ("The recording of the home page").
  - **Three-column documentation layout (`.layout-documentation`):** shared by Guide, Reference (`/ref/`), and Notes (`/notes/`):
    - **Top bar (`.bar`):** sticky header with logo, `Formula`, direct links to Overview, Benchmarks and GitHub, native Documentation and Project disclosures, site-wide `/` search input, and a native `<details class="bar-menu">` mobile drawer under `720px`. The bar keeps one row: when its links do not fit on one row, whatever the width, `site/nav.js` sets `.bar-compact` and the bar shows the drawer menu of narrow screens. The test reads the bar itself (an item of the row whose middle is off the middle of the first item), at load, when the fonts are ready, and at each change of the width of the bar (a `ResizeObserver`), so a new link needs no new breakpoint. The class needs `::details-content`, which keeps the left tree visible while the menu is closed; with no script, or without that selector, the bar wraps. `--bar-offset` is the real height of the bar, which `nav.js` sets (`--bar-height`, `45px`, with no script); every anchor target has `scroll-margin-top: calc(var(--bar-offset) + 16px)`, the sticky outline sits under the bar, and the scroll-spy reads that margin.
    - **Left sidebar (`.tree`, `256px` fixed at `>= 720px`):** hierarchical navigation tree with CSS tree lines (`ul.tree-lines`). It links to the Guide page, groups Reference modules under `base:` and `library/`, and lists Notes articles. The Reference group roots link to parent modules such as `std:crypto` with their submodules below.
    - **Guide contents:** the Guide body has a hand-written table of contents with selected links grouped by task. It helps readers browse without JavaScript and does not specify which sections search indexes.
    - **Center column (`.text`):** `80ch` prose measure with full-width tables, code blocks, and SVG figures, breadcrumbs (`.crumbs`), and previous/next footer links (`.neighbours`).
    - **Right sidebar (`.outline`, `240px` sticky at `>= 1100px`):** native `<details class="outline">` ("On this page") showing grouped monospace symbols on Reference pages and the versions on the changelog page, with scroll-spy (`aria-current="location"`) in `site/nav.js`. Guide and Notes pages have no outline.
- **Presentation rules:** No colored left borders. Hierarchy and active state use spacing, neutral hairlines, text weight and full-row backgrounds. Delete copy that repeats a heading or another control. Badges appear only for exceptions; declaration kinds and overload counts are plain text. A row with one destination is one link across the full row. Media and the terminal player reserve their final size so loading causes no layout shift. The terminal player shows one row skeleton that matches the recording grid. Both layouts use the same footer. At widths up to 540 px, put “Developed in France” on its own line. At larger widths, put it next to the maker. Hide the decorative flag from assistive technology. Keep each footer link on one line.
- **Reference pages (`build/site/ref/`):**
  - `ref/index.html` groups modules by collection: `base:`, `std:` and `formula:`. Show each module and its summary once.
  - `ref/<collection>/<module>/index.html` holds the overview, declarations, layout tables, references, GitHub source links and examples.
    For example, the checker page is `ref/formula/checker/index.html`. Its overview comes from the module comment in `src/checker/doc.fm`.
- **Unified search:** `build/site/search-index.json` covers the Guide, Notes pages, every Reference module and symbol, and each changelog version.
  The generator uses the Guide body it already read. It adds one entry per distinct `h2` or `h3` anchor.
  It strips markup from each heading before decoding HTML entities. If the Guide is absent, only the Guide page entry remains for it.
  The first query starts `site/search.js` as a worker. Pending queries share one request for the index.
  After success, the worker keeps the parsed index. If loading fails, the next query can retry.
  The worker ranks matches by class, then by length. The original index order resolves ties.
  It returns at most 20 results. `site/nav.js` accepts only the current request.
  When the query changes, the panel clears the selection and removes all links before the next response.
  Clearing the field, pressing Escape or clicking outside cancels the request even before the panel opens.
  The compact drawer keeps one scrollable column without overlap and scrolls to show the search field and first result.
- **Addresses for search engines:** each page names one canonical address under `SITE_ADDRESS`, the form that the links of the site use (`guide/`, `ref/std/strings/`, `changelog`). GitHub Pages answers for the same page at `x.html`, `x` and `x/index.html`; without a canonical link, a search engine splits one page into several. `sitemap.xml` lists the same addresses, from the list that writes the pages, so a page cannot be written and left out of it. `robots.txt` names the sitemap. The home page carries `WebSite` structured data, which gives the name that a search engine shows for the site.

Desktop sidebars scroll independently to reveal the current link. Moving the document
to reveal a sidebar link can undo the original anchor jump. At the end of the page,
several anchors can share the same scroll position. Prefer the requested heading if
it cannot reach its scroll margin. Otherwise select the last heading on a full scroll.

## Home page examples

Put a short introduction beside a set of runnable language examples. Use the
paper layout around a dark code panel. Keep compiler facts below the examples.
Use geometry once, as the example of typed reflection and compile-time execution.

Keep complete programs in `site/examples/`. The home template marks their
positions. The site generator renders the files with compiler tokens and
publishes the original files for download. The docs check runs those same files
and checks their exit status, including 21 for geometry. Keep code out of the
home template so the published code cannot drift from the runnable examples.

Without JavaScript, the example links jump to the full examples. With JavaScript,
the links become tabs with arrow, Home and End navigation. Copy reads the rendered
code, and the download link stays available if the clipboard is unavailable.

## Diagnostic reference

Keep Guide, Reference, Compiler Errors and Analyzers together under Documentation.
Put Notes, Changelog, Sources and SKILL.md under Project. Use the same links in the
mobile drawer. Opening a group must not change the measured width of the header.
Keep keyboard access, current-page state and links that work without JavaScript.

Use stable links at `analyzers/<ID>/`. The catalog and search must agree with
`formula check --list-rules`. Reject missing or stale examples during generation.
Each entry shows the tradeoff, before and after code, severity, configuration and
whether a typed fix exists. Do not present a manual rewrite as an automatic fix.

## The changelog page

Status: **implemented on 2026-12-09.** The other programs of the owner have a changelog page and a feed; formula had only the file.

- **`CHANGELOG.md` is the only source.** `formulatool site` writes `build/site/changelog.html` and the Atom feed `build/site/changelog.xml` from it, with the parser of `std:devenv/project` (`changelog_parse`) that `formulatool check`, `formulatool release-changelog` and `formulatool release-notes` use. The page and the file cannot diverge. A file that the parser refuses stops `site`: a typo breaks the build instead of a version that disappears from the page.
- **GitHub Pages serves the page at `/changelog`**: `https://formula.modus.systems/changelog`. The links of the site name `changelog.html`, which Pages also serves and which works from the folder `build/site`. Each version is a section with its number as the anchor of its heading (`#0.15.0`), its date and its subsections, newest first. The anchor is on the `h2`, not on the section, so the jump keeps the heading under the top bar. `formula upgrade` links to `https://formula.modus.systems/changelog#<version>` (scene 8 of [../features/recordings.md](../features/recordings.md)).
- **The fragments of `changelog.d/` show first, under "Not released yet"** (`#not-released-yet`). The site deploys at each push to master, so the page also says what the next version brings. One procedure (`changelog_sections_from_fragments`) orders them for the page and for the release: by subsection in the order of Keep a Changelog, then by file name, which starts with the time. One procedure reads a fragment (`fragment_parse`): it holds every rule of the name and of the text, and `check`, the release and the page call it, so a fragment that `check` accepts is the fragment that the page shows.
- **The feed holds the released versions only.** An Atom entry needs an id and a date that do not change; the fragments change at each push. The `updated` date of the feed is the date of the newest version, not the time of the build, so the bytes of the feed are a function of `CHANGELOG.md`. The content of an entry is the HTML of its subsections, escaped.
- **The entries use bold, code and links only.** The inline renderer of `std:devenv/project` covers them and escapes the rest; a section that Keep a Changelog does not name fails `formulatool check`.
- **The page does not show the introduction of the file.** It speaks of "this file" and links `changelog.d/` by a relative path that the site does not have.
- **The top bar links to the page**, next to Guide, Reference and Notes. The right sidebar is the outline of the versions. The search indexes the page, each version, and each change of a released version under its bold summary, which links to the anchor of its version: a reader looks for a feature by its name, not by the number of a version.
- **`CHANGELOG.md` follows the form of `trame:changelog`**, as the other programs of the owner do: no `## [Unreleased]` section (the fragments are what is not released), and the link of each version at the end of the file (`[0.15.0]: https://github.com/sachahjkl/formula/releases/tag/v0.15.0`), newest first.
- **One procedure writes the file** (`changelog_write`): the title, the introduction, each version with one empty line around each heading, then the links. `formulatool release-changelog` parses the file, adds the version from the fragments and writes it with that procedure. `formulatool check` requires a link for each version, the link of this repository, and a file equal to its canonical form; it names the first line that differs. A file edited by hand into another form fails the check, so the file stays the output of the writer.
- **The notes of a GitHub release are the section of its version.** `formulatool release-notes <version>` prints the subsections of that version as Markdown; the release workflow publishes them and holds no text of its own.
- **The numbers of the benchmarks come from one file.** `site/benchmarks.html` holds `{{BENCHMARKS}}` and `site/index.html` holds `{{BENCHMARK_SUMMARY}}`; `formulatool site` fills both from `benchmarks/results.tsv`, the file that `formulatool bench` writes: the conditions of the run, the count of programs within the goal of 1.5 times C, the table of each language with the ratios of formula to C (green at or below C, red above the goal), and the geometric mean. The site stops when a folder of `benchmarks/` has no row ([benchmarks.md](benchmarks.md), "One source for the published numbers").
- **The download section of the home page shows the newest version.** `site/index.html` holds `{{CHANGES}}` in the box of the downloads, and `formulatool site` replaces it with `changelog_summary_html`, under a hairline: the date of the newest version; the bold summaries of its first six entries in the order of the file (Added, then Changed, then Fixed), each linked to the version on the page; the count of the other changes; "Not released yet: N changes", linked to `#not-released-yet`; and links to the page and the feed. A second section under the downloads would read as another subject; one box reads as one release.
- **Six summaries, one line each.** Under the three cards they make two columns of three rows; a long summary ends with an ellipsis, and its link leads to the whole entry. Six show the shape of a version (six of the 19 changes of 0.15.0) and keep the section a download section; a seventh starts a fourth row.
- **The version is said once.** The heading "Download v<version>" gives it, so the changes do not repeat it. `site` refuses a `FORMULA_VERSION` that is not the newest version of `CHANGELOG.md`: a release changes both in one commit, and the page must not show the changes of one version under the downloads of another.
- Refused: **a page written by hand**, or a second parser in JavaScript. Two copies of the history drift apart.
- Refused: **the fragments in the feed.** An entry that changes at each push and then disappears at the release is noise in a reader.

## The recording of the home page

Status: **made with `formulatool record-demo` on 2026-12-09.**

- **It shows the path of a person who uses formula.** `site/demo.cast` (asciicast v2, 96×34, about one minute) records one tmux pane:
  1. `nvim stats.fm`: a short program typed at the pace of a person: a data-oriented procedure, a `main` that prints its result, and an `@(test)` with `testing.expect_value`. It holds one typo of a local name (`totl`).
  2. `formula check stats.fm`: the error, with its line and its caret. The compiler gives no `help: did you mean` line today; the recording shows what it gives.
  3. `nvim +9 stats.fm`: the word is fixed.
  4. `formula test stats.fm`, then `formula build --release stats.fm -o stats`, `./stats` and `ls -sh stats`.
  5. `formula measure --release stats.fm`: the phases and their times.
- **Each byte of output is the output of the programs.** `formulatool record-demo` (`tools/formulatool/src/commands/record_cmd.fm`) writes the session into `build/record_demo`, starts `asciinema rec` around `tmux new-session`, and presses the keys with `tmux send-keys`, one at a time, at a fixed irregular pace. bash signals each prompt on a channel of tmux (`wait-for`), so the tool waits for the end of each command, bounded, with no race.
- **Nothing comes from the machine that records.** The pane runs a bash with readline (`RECORD_DEMO_BASH` of the shell `recording` of the flake) that reads no rc file; its prompt comes from `tmux -e`. nvim starts with `--clean -u tools/formulatool/src/recording/init.lua`: line numbers, the built-in dark scheme `habamax` on the black of the player, and the syntax of Odin, as formula has no syntax file of its own. `HOME` and the XDG folders point into `build/record_demo`. `ls -l` would print the user and the date, so the session shows `ls -sh`.
- **The post-processing keeps the bytes of the output.** It writes a header with no command line and no environment, keeps the output events only, caps each pause at 2 s (the player does not read the idle limit of asciinema), ends the cast where tmux leaves the alternate screen (after it comes the terminal from before the session), and holds the last screen for 3 s.
- **nvim writes no synchronized output** (`termsync` off). With it, tmux redraws the whole pane at each key, and the cast grew to 2 MB; without it, about 120 KB (11 KB compressed).
- **The player is checked against an emulator.** After the recording, `record_demo` builds the site and compares two screens at 12 times of the cast. One is the rows of the player in headless Chromium, opened at that time with `?t=`. The other is the screen of the emulator of asciinema: `asciinema convert -f txt` on the cast cut at that time, where a line that the terminal wrapped is cut again at 96 columns. One row that differs fails the command; `record_demo --check` compares only.
- **The rows of the player are a little shorter than the box glyphs.** `│` of Paper Mono spans 1.24 em. Rows of 1.38 em left a gap between two `│`, so the lines of a table broke into dim dashes that vanish at 1× (the separators were in the grid all along); rows of 1.22 em join them, as a terminal does.
- **The player draws what tmux and nvim write**: a scroll region, insert and delete of lines and characters, erase of characters, scroll, index and reverse index, repeat, the line-drawing set, the alternate screen, and a wide character on two columns. It drops queries and strings (OSC, DCS, APC).
- **On a narrow screen the text keeps a readable size** (10 px at least), and the screen scrolls sideways, with a dark scrollbar.
- **`record_demo` is opt-in.** It needs asciinema, tmux, nvim and chromium (`nix develop .#recording`); `formulatool test` does not run it.
- **The recording is made again when the command line lands** (`ROADMAP.md`).
- Refused: **a recording written or edited by hand.** The output on the home page must be the output of the compiler.
- Refused: **a script outside the project.** The first recording of this page came from one, and it could not be made again; `AGENTS.md` wants automation as commands of formulatool.
## Refused forms

- **Breakpoints for the top bar.** A table of heights or widths measured for the links of today breaks at the next link, and a bar of four rows hides a quarter of a small screen. The bar decides from its own layout.
- **A second parser outside the compiler.** A regex or secondary parser drifts from the compiler on contextual keywords (`interface`, `module`), polymorphic types, and struct layouts. `formula docs` and `formula tokens` keep one lexer, one parser, and one typechecker.
- **External static site generators or JS frameworks.** The site is plain HTML, CSS, and small vanilla JS built directly by `./build/formulatool site`, matching the archival paper aesthetic of `site/style.css`.
