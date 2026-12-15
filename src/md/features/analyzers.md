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
    Batch --> Builtin["FM1001–1014: simplifications<br/>FM2001–2007: quality checks"]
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

Expose each typed simplification once. FM1001–FM1014 report a byte range and a replacement.
The editor offers one edit. Migration selects rule IDs or the effective policy, batches
non-overlapping edits, then checks the result in memory. An enclosing edit takes precedence.
Recheck nested matches on the next pass. Reject an unstable result before writing.
Obsolete syntax still needs a token pass before the checker can build a typed tree.
FM2001–FM2007 report suspicious code. Do not silently remove side effects.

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
