# Documentation and reference generation

## Purpose

The documentation system turns compiler facts and plain `//` comments into a static HTML reference site and verifies that every documented example and symbol link stays true. The compiler is the single source of truth: no second parser reads `.fm` files.

## Doc comments

- **Plain `//` comments only.** A doc comment is a contiguous run of `//` lines directly above the `#module` header, a top-level declaration, a `struct` field, an `enum` member, or a `union` variant.
- **Separation by blank line.** An empty line breaks the run, so copyright headers or section banners separated by a blank line do not attach to the declaration below.
- **Trailing single-line comments.** When a `struct` field, `enum` member, or constant has no leading doc comment block, a trailing `//` comment on the same line attaches as its doc comment.
- **Module doc comment.** Either the contiguous `//` block directly above `#module name` or the contiguous `//` block directly after `#module name` (before the first `#import` or declaration, with at most one blank line after `#module name`) documents the module.
- **No Javadoc tags.** Do not use `@param`, `@return`, or XML tags. Write plain technical prose and refer to parameters by name in backticks.

## Cross-references and runnable examples

- **Backticked symbol references.** Inside doc comments, `` `Name` `` or `` `mod.Name` `` resolves against the symbols of the current module and all documented modules. Resolved references render as clickable links with hover tooltips showing the target signature and first doc sentence.
- **Runnable example blocks.** A fenced ```` ```formula ```` block inside a doc comment is a runnable example. Each example must compile and run under `formula` (returning `0` or passing `#assert` / `assert` checks). The project tool extracts and runs every example during verification so examples cannot drift from the language or libraries.

## Compiler commands (`src/driver/docs.fm`)

- **`formula docs [--private] <folder_or_file|base:builtin|base:intrinsics|base:compiler>`** runs the real front end (`Source`, `Program`, `Types`, with `check_only = true`) and writes deterministic JSON to stdout:
  - `module`: module name, source path, module doc comment, and ordered list of files.
  - `declarations`: ordered list of public declarations (or all declarations with `--private`), in source file and declaration order. Never walks a hash table.
  - Each declaration gives `name`, `kind` (`proc`, `struct`, `enum`, `union`, `bit_set`, `distinct`, `type`, `const`, `var`, `proc_group`, `builtin`), `file`, `line`, `signature` (raw source signature text), `doc`, `attributes`, `interfaces` (`$T/interface S` constraints), `where` clauses, and `refs` (referenced type/symbol names inside its signature for cross-references and reverse references).
  - `struct` declarations add compiler-computed `size`, `align`, and `fields` (`name`, `type`, `offset`, `size`, `using`, `doc`).
  - `enum` declarations add `backing` and `members` (`name`, `value`, `doc`).
  - `union` declarations add `size`, `align`, and `variants` (`type`, `doc`).
  - `proc` declarations add `call_form`, `params` (`name`, `type`, `default`), and `results` (`name`, `type`).
- **`formula tokens <file>`** runs the real lexer (`lex`) plus exact comment scanning over the gaps between tokens, and writes deterministic JSON spans (`{"tokens":[{"k":"kw","s":0,"e":6},...]}`) with classes `kw`, `dir`, `ty`, `fn`, `lit`, `op`, `cm`, `ident`, `punct`.
- **Determinism.** Both `clang` and `chibicc` builds produce identical bytes for `formula docs` and `formula tokens`.

## Static site and reference generator (`tools/formulatool/commands/site_cmd.fm`, `tools/formulatool/commands/docs_cmd.fm`)

- `./build/formulatool site` generates `build/site/ref/` from `formula docs`, copies static assets (`style.css`, `hints.js`, `nav.js`, `og.png`, `SKILL.md`, `logo.svg`, `wordmark.svg`), frames hand-written pages (`index.html`, `guide/`, `notes/`, `sources/`) in a shared HTML layout, writes the changelog page and its feed ("The changelog page"), and emits `build/site/search-index.json`.
- **Two layouts, one archival paper identity (`site/style.css`):**
  - **Presentation layout (`.layout-presentation`):** single-column `.page` for the home page (`index.html`), with the sticky top bar (`.bar`), site-wide search, and consistent footer (`.foot`).
  - **Three-column documentation layout (`.layout-documentation`):** shared by Guide, Reference (`/ref/`), and Notes (`/notes/`):
    - **Top bar (`.bar`):** sticky header with logo, `Formula`, primary links (`Guide`, `Reference`, `Benchmarks`, `Notes`, `Changelog`, `Sources`, `SKILL.md`), site-wide `/` search input, and a native `<details class="bar-menu">` mobile drawer under `720px`. The bar keeps one row: when its links do not fit on one row, whatever the width, `site/nav.js` sets `.bar-compact` and the bar shows the drawer menu of narrow screens. The test reads the bar itself (an item of the row whose middle is off the middle of the first item), at load, when the fonts are ready, and at each change of the width of the bar (a `ResizeObserver`), so a new link needs no new breakpoint. The class needs `::details-content`, which keeps the left tree visible while the menu is closed; with no script, or without that selector, the bar wraps. `--bar-offset` is the real height of the bar, which `nav.js` sets (`--bar-height`, `45px`, with no script); every anchor target has `scroll-margin-top: calc(var(--bar-offset) + 16px)`, the sticky outline sits under the bar, and the scroll-spy reads that margin.
    - **Left sidebar (`.tree`, `256px` fixed at `>= 720px`):** hierarchical navigation tree with CSS tree lines (`ul.tree-lines`) highlighting the active branch via `:has([aria-current])`, listing Guide sections, Reference modules grouped under `base:` and `library/` with symbol counts and clickable parent-module group roots (`is_group_root` linking `std:crypto`, `std:compress`, `std:media/image` directly with their submodules), and Notes articles.
    - **Center column (`.text`):** `80ch` prose measure with full-width tables, code blocks, and SVG figures, breadcrumbs (`.crumbs`), and previous/next footer links (`.neighbours`).
    - **Right sidebar (`.outline`, `240px` sticky at `>= 1100px`):** native `<details class="outline">` ("On this page") showing grouped monospace symbols on Reference pages and the versions on the changelog page, with scroll-spy (`aria-current="location"`) in `site/nav.js`. Guide and Notes pages have no outline.
- **Reference pages (`build/site/ref/`):**
  - `ref/index.html`: module directory grouped by `base:` and `library/`.
  - `ref/<module>.html`: module overview, highlighted declarations with clickable cross-references and hover tooltips, struct field layout tables (name, type, offset, size, doc), reverse references ("Taken by", "Returned by", "Used in"), GitHub source links (`file#Lline`), and rendered examples.
- **Unified search (`build/site/search-index.json` + `site/nav.js`):** indexes Guide sections, Notes pages, every Reference module and symbol, and each version of the changelog, so `/` search works from every page on the site.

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
- Refused: **a page written by hand**, or a second parser in JavaScript. Two copies of the history drift apart.
- Refused: **the fragments in the feed.** An entry that changes at each push and then disappears at the release is noise in a reader.

## Refused forms

- **Breakpoints for the top bar.** A table of heights or widths measured for the links of today breaks at the next link, and a bar of four rows hides a quarter of a small screen. The bar decides from its own layout.
- **A second parser outside the compiler.** A regex or secondary parser drifts from the compiler on contextual keywords (`interface`, `module`), polymorphic types, and struct layouts. `formula docs` and `formula tokens` keep one lexer, one parser, and one typechecker.
- **External static site generators or JS frameworks.** The site is plain HTML, CSS, and small vanilla JS built directly by `./build/formulatool site`, matching the archival paper aesthetic of `site/style.css`.
