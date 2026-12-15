# Native analysis rules

A project compiles its rules with the Formula driver. Its entry point passes a slice of
descriptors to the driver. Each descriptor names an ID, a short name, a default severity,
the syntax of interest and a procedure. Built-in simplifications use the same path.
A linked pack uses the compiler's type system to check the interface. New rules require
no compiler source changes. The compiler does not execute paths from EditorConfig.

## Data flow

```mermaid
flowchart TD
    Config[".editorconfig"] --> Policy["std:devenv/editorconfig<br/>effective properties per path"]
    Policy --> Format["fmt: layout per file"]
    Policy --> Active["Enabled rules and severities"]
    Flags["-W groups and individual options"] --> Active
    Active --> Cache["Build cache key"]
    Native["Project driver<br/>Rule descriptors"] --> Active
    Source["Source or LPF document revision"] --> Check["Parser and type checker"]
    Check --> Marks["Four checks on marks and bindings"]
    Check --> Batch["Shared typed tables<br/>batches of node indices"]
    Active --> Batch
    Batch --> Builtin["A1001–1014: simplifications<br/>A2001–2007: quality checks"]
    Batch --> Custom["Project callbacks"]
    Builtin --> Results["Ordered diagnostics and replacements"]
    Custom --> Results
    Marks --> Results
    Active --> Results
    Results --> CLI["CLI text / JSON"]
    Results --> Fix["migrate: selected edits"]
    Fix --> Verify["Check the new source before writing"]
    Results --> LPF["LPF shared memory<br/>document + revision + byte span"]
```

## Selection and fixes

Expose each typed simplification once. A1001–A1014 report a byte range and a replacement.
The editor offers one edit. Migration selects rule IDs or the effective policy, batches
non-overlapping edits, then checks the result in memory. An enclosing edit takes precedence.
Recheck nested matches on the next pass. Reject an unstable result before writing.
Obsolete syntax still needs a token pass before the checker can build a typed tree.
A2001–A2007 report suspicious code. Do not silently remove side effects.

A silent rule supplies editor fixes without CLI output. Suggestions reach the editor and
the CLI. Neither counts as a warning or an error. Store only builds without diagnostics
in the artifact cache so a cache hit cannot hide a configured message.

For build and check, start with defaults and the policy of each file. Apply group switches,
then individual switches. The last switch at equal specificity wins. Accept IDs and unique
rule names. Use `-Wall` for standard warnings, `-Wextra` for additional quality checks,
`-Wsimplify` for typed rewrites and `-Weverything` for the whole registry.
`-Werror` promotes enabled warnings. `-Werror=ID` also enables a rule.
`-Wno-error=ID` exempts an enabled rule without enabling it. Disabling a rule takes it
out of promotion. Hash effective severities on both cache paths. Keep mandatory errors
outside this policy. The existing `--warnings error` controls exit status.

Compilation checks every procedure in modules that receive diagnostics. Otherwise a private
procedure in a project import can disappear from build diagnostics but remain in check.
Dependency bodies still follow reachability. Emission only needs reachable procedures.

## Execution model

A separate process needs a stable snapshot of the typed tree. A shared library needs
a stable binary layout and a host loader. Neither pays for itself here. The project
tool and the compiler already build from Formula. Link the rules once. Borrow the source,
node, token and type tables in the process. Do not copy the tree across LPF.

Resolve policy by file. Exclude dependencies and skip disabled rules before building any
index of syntax. Dispatch in batches, never through an indirect call per node. A callback
must treat all borrowed data as read-only. Scratch storage dies after the file.
Only a typed match needs the closing token of a group. Reuse the parser's group scan
on that span. A complete table of edit slots belongs to migration, where edits interact.
Keep findings in source order. Copy their messages and edits into program storage.
The compiler identity covers the native rule code. The cache also needs the effective
severity of each rule. A rule cannot depend on the clock, the network or other files.

The command line and LPF consume the same diagnostics. LPF messages already carry the
document ID and revision. A single edit replaces the diagnostic byte span. A flag
distinguishes a deletion from a missing edit. Keep the 36-byte diagnostic record.
Use its spare 16 bits for the replacement length. Store replacement bytes immediately
after the detail in the existing string pool. Check the range before exposing a view.
Omit an edit above 65535 bytes. Never discard the diagnostic because an edit does not fit.
An editor must reject stale revisions and spans that split a UTF-8 character.

## Proposed: discover native packs without a build program

A loose file gets the standard registry. For a project, use the nearest `lexicon.lex`
of the explicit root, even for one file. Resolve pack paths relative to that manifest.
For example, `lexicon { analyzers = ["./tools/lint", "vendor/name/path"], }`
loads two packs in order. Each exports `rules :: proc() -> []checker.Rule`.
Append each explicit `--analyzer` path relative to the working directory.
If migration roots select different packs, require separate invocations.
Use `--no-analyzers` to skip project packs and keep the standard registry.
A linked driver already has its registry, even if a pack returns no rules.
Never rediscover packs from its arguments or during its own build.
Use the normal vendor and `pins.lex` checks. An imported file cannot add executable
code to the registry. An explicit `--analyzer` adds a pack for this invocation.
Canonicalize and deduplicate pack paths. Reject conflicting IDs under the existing
namespace rules. Keep severity in the existing policy, including `-W` overrides.
An explicit `default_severity` can replace the binary default on a rule.

Build a host driver from the compiler and the selected packs, even for a cross target.
Disable pack discovery during this build. The driver receives the original target.
Share the driver between build, check, migration and LPF. Key it by compiler identity,
host, build options, ordered packs and their transitive inputs. Publish a complete
driver atomically. A policy change invalidates findings, not the driver.
Keep the generated source in the cache. Use the original root to resolve pins.
Build without analysis policy. Reuse the artifact manifest and run the result
from a private staging folder. A pack with `#run` bypasses the artifact cache.

Native packs execute with the user's privileges. Require project trust in the editor
before building or running one. Keep built-ins available in untrusted folders.
If a requested pack fails, fail the CLI command. In LPF, show the failure and invalidate
its actions. Replace the provider only after the new driver is ready.

## Proposed: quick fixes and refactorings

An action has a stable ID within its owner, a display title, a kind, an optional
availability check, an edit producer and a `fix_all` capability. Titles are not keys.
A `Quick_Fix` addresses a finding. A `Refactor` expresses a user choice. It can attach
to a finding or register independently by syntax kind and selection. A selection
query must work without a diagnostic. Disabling a rule hides its attached actions.

For example, grouping digits and extracting a constant can share one finding.
Only grouping digits is safe to repeat automatically. `Fix All` is a scope for one
action, not a third kind. Select by owner ID and action ID, never by rule alone.
Default `fix_all` to false. Exclude interactive actions and voluntary refactorings
from automatic runs. Never select the first alternative by registration order.

Keep cheap inline replacements. Give each a stable quick-fix identity and reuse its
edit in migration. Reserve `replace` for this action. Select an occurrence with
`migrate --action OWNER:ID --offset BYTE`, or select the document with `--fix-all`.
A query without an offset lists the actions for the entire file.
Discover other actions on request. Compute edits only for the
selected action. Callbacks return UTF-8 byte edits, never write files and never
retain a batch pointer. Reuse typed matches and the migration planner in CLI and LPF.

```mermaid
flowchart LR
    Finding[Diagnostic] --> List[Available actions]
    Cursor[Cursor or selection] --> List
    List --> Choice[Owner ID + action ID]
    Choice --> One[One occurrence]
    Choice --> All[Fix All if eligible]
    One --> Plan[Validate edit plan]
    All --> Plan
    Plan --> Preview[Preview or apply]
```

LPF needs a negotiated list and resolve operation for deferred actions. Bind each
opaque handle to the provider generation, checked snapshot, document and revision.
Reject stale handles after edits, dependency or policy changes, cancellation or restart.
Recheck applicability before resolving. Never use a raw node index across snapshots.

Start with one document per action. Treat all its edits as one undoable change.
Validate ranges, UTF-8 boundaries and the original revision again at application.
Deduplicate identical edits. Reject conflicting edits, including different insertions
at the same offset. Never apply half a refactoring. For repeated simplifications,
reuse migration's outer-first passes and stability check. Recheck the proposed source
before writing. A project-wide run must report skipped and failed files explicitly.
Cross-file actions need a versioned workspace transaction before they can be enabled.

## Shared parameters and host responsibilities

`std:devenv/actions` owns the parameter schema and checks common to CLI and LPF.
Use stable IDs for fields and choices. Labels are display text. A declared default
and an explicit empty string are distinct from an absent argument. Check the schema
once at registration. Validate supplied values before invoking a producer. Use bounded
borrowed slices: a small form needs neither a map nor an allocation per resolution.
The host collects text, identifiers, choices and booleans. The provider checks language
syntax, scope and collisions against the same snapshot. Return errors by field ID.
No callback can wait for UI input. A CLI invocation without required inputs fails.

The provider proposes edits. The host owns the preview, document locks and undo.
Stage edits against all original versions and check the virtual result. Commit one
undo group only after every version still matches. Reject the entire plan on conflict.
An editor without workspace transactions must decline multi-document actions.
For disk writes, recovery requires a journal. Renaming each file separately does not
give readers an atomic workspace snapshot.

Bind editor trust to the canonical root, compiler identity and a verified digest of
executable inputs. Check before discovery evaluates project code, including build
programs and compile-time execution. Run only the authorized snapshot. On revocation,
stop the provider and discard pending handles. Built-in analysis is safe in an
untrusted project only if the host also prevents other project code from running.
