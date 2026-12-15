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
    Active --> Cache["Build cache key"]
    Native["Project driver<br/>Rule descriptors"] --> Active
    Source["Source or LPF document revision"] --> Check["Parser and type checker"]
    Check --> Marks["Four checks on marks and bindings"]
    Check --> Batch["Shared typed tables<br/>batches of node indices"]
    Active --> Batch
    Batch --> Builtin["FM1001–3<br/>migration matchers"]
    Batch --> Custom["Project callbacks"]
    Builtin --> Results["Ordered diagnostics and replacements"]
    Custom --> Results
    Marks --> Results
    Active --> Results
    Results --> CLI["CLI text / JSON"]
    Results --> LPF["LPF shared memory<br/>document + revision + byte span"]
```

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
