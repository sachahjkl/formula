# LPF bindings

## Shared channel descriptors

On Linux and Darwin, keep each shared descriptor above the standard stream slots.
An editor can start with one or more streams closed. The spawn action rejects a channel in any of those slots.
Create the descriptor with close-on-exec. Let the supervisor pass only that descriptor to the provider.
Restore close-on-exec when the provider attaches. A later launch must select the descriptor again to inherit it.
Closing a descriptor leaves its mapping valid. Unmap each view only after its local users stop.

## Shared memory on Darwin

Unlink the exclusive POSIX shared memory name immediately. Only the descriptors and mappings keep the object alive.
Use private permissions and fresh random bytes for each name attempt.

Darwin rounds POSIX shared memory allocation up to a page. Check attachment against the size that `fstat` returns.
Keep the requested view length so page padding does not change the LPF protocol or geometry.
On attachment failure, leave the descriptor with the caller so it can retry.

macOS 13 (Darwin 22) exports the XNU shared ulock operations through libSystem.
Use the shared comparison opcode so the kernel keys the wait by backing object and offset.
A virtual address is not an identity shared by the host and provider.
A user-space acquire load can fault the word into memory before XNU compares it.
A zero timeout polls once without calling the kernel. A positive timeout bounds one kernel wait.
As on Linux, callers recheck the condition after a wake or interruption.

## Provider lifetime on Darwin

The doorbell cannot detect editor death. Closing the editor's descriptor leaves the provider's mapping live.
The supervisor supplies its PID in `FORMULA_LPF_OWNER_PID` at each spawn. Keep the arguments and shared layout unchanged.
Consume the entry at startup so descendants do not inherit an old owner.
If an editor omits the entry, watch the initial direct parent. Reject PID 1, which adopts ordinary orphans.
Reject an invalid PID or one that differs from the direct parent. A wrapper must use `exec` to preserve that parent.

Check the parent before and after arming a private kqueue with `EVFILT_PROC` and `NOTE_EXIT`.
Registration observes future events and binds to the process object. The second parent check covers a missed exit or a reused PID.
Arm the default provider before attachment. Arm the approved launcher before it loads the project.
The launcher leads a dedicated group. The generated driver inherits the group and watches the launcher as its direct parent.
Arm the driver before the global initializers and `@(init)` procedures. Both can call pack code before `main`.
Skip the watch for project inspection. If the watch cannot start, fail before publishing `Ready`.

One provider thread owns the queue until process exit. It remains armed during normal shutdown and worker joins.
Start it through a C entry point that uses no Formula context. The driver can still be writing the default context.
The usual thread entry copies that record. Even a worker that supplies its own allocators can race with those writes.
Keep one watch record per process in zero-initialized storage. A global initializer must never overwrite that record.
If the owner exits, terminate the provider without waiting for the rings or callbacks.
Keep the approved Mach-O image in memory until publication. Use the same mutex for publication, directory cleanup and group termination.
Remove the directory after spawn. The running image keeps its vnode.
A stopped provider can act only after it resumes. A live editor can still close the channel with the normal shutdown protocol.

## Document allocation failures

An initial transfer invalidates the previous generation before it allocates storage.
Reject the transfer and clear the slot if either metadata copy or the text reservation fails.
An empty path or language must mean the sender omitted it. A missing copy can change how the provider resolves imports.
Do not retry a failed reservation through smaller appends. A provider must know immediately if it cannot hold the declared text.

Edits have a different commit point. The provider still owns a complete revision until the edit succeeds.
If growth or a batch reservation fails, keep that revision and its bytes so the host can retry.

## Effect evidence

Negotiate CAP_HOVER_EFFECTS to keep source comments separate from checked evidence.
Send the original blocking record unless the client also negotiates CAP_HOVER_FILESYSTEM.
Then append a filesystem record from the same search. Never repeat the search for the second effect.
Keep the legacy note for clients without structured evidence.
Report a declaration or one ordered witness. Include the selection of a default and a resolved binding when available.
If a search stops at a known call, retain its location as a frontier, not a witness.
Do not label an ordinary procedure unknown just because implicit calls are outside the search.
Only a complete negative proof permits Absent. Drop an oversized proof as a unit and report the limit.
After a semantic error, trust only an unambiguous binding to a written declaration for its explicit contracts.
Do not traverse partially checked bodies. Return Unchecked instead of carrying a path over from an older revision.
Apply this rule to both effects. Keep negative contracts as annotations, never as proof of absence after an error.
If positive and negative annotations conflict, report Unchecked for that effect.
Keep the 256-node search budget and at most 32 source steps. Never reopen a file for a location.

Hover, definition, completion and diagnostics for the same document share a checked snapshot.
Apply synchronized Formula buffers over disk sources. Use the active document's logical path for relative imports
and project configuration. Use canonical paths of existing files to match buffer identities and recover collection membership.
A document mutation or save invalidates the snapshot. Queue diagnostics again for complete open documents.
A dependency can change the result without a revision change in its importer, and the provider keeps no reverse import index.
If the host publishes a revision before the edit arrives, keep diagnostics pending until the mirror catches up or the document closes.
A save also invalidates the disk AST cache. Reset the cache after its worker and checked program release it.
Invalidate the previous action snapshot before resolving settings for another request.
If the provider cannot obtain a complete policy for the document or any project input,
it cannot establish that the action still applies. Refuse the action and discard its key.
Keep the diagnostic from a failed policy lookup. An editor needs the path and the reason to repair the settings.
Publish that diagnostic for the current revision, even when no checked target is available.
Treat the checker's failure state as authoritative. A repair on disk cannot validate a previous check.
If the overlay set is ambiguous, incomplete or over its budget, omit cross-file locations and blocking evidence.
In the default provider, one worker loads and checks copies of the document sources.
The provider continues to receive editor messages while the worker runs.
On Linux, open seekable inputs with `O_NONBLOCK`. Otherwise a named pipe with a source suffix can wait
for a writer before the seek rejects the input. Cancellation cannot interrupt a regular file system read.
An input change cancels the build at a checker boundary.
Approved native packs run serially with actions because their callbacks can share process state.
Cancelling a request drops its reply. It can leave the shared build available for other queries.
Keep one checked document per provider. Changing the active document can require another check.
Drain editor messages before publishing a checked query response. If the response ring is full,
keep the encoded reply until the next publication attempt. Check its request and source generation again.
Return the open document ID and logical path when a definition or reference uses its buffer.
Do not report fragment offsets as document offsets.
Rendering neither loads source files nor runs project code.
The loader still discovers module members on disk. A buffer can replace an existing member by path.
Hard links do not share an overlay. Changes on disk require an editor notification to invalidate a cached check.
The two rings do not publish lifecycle messages and replies atomically.

Bind the exact declaration or direct call before adding evidence. Follow resolved calls across checked modules.
Share 256 work units between body nodes and default argument matching. Skip matching for signatures without executable defaults.
Share a second budget of 256 units between local binding checks and callback frames.
Keep the call site that supplied the callback in the path. Do not combine arguments from separate calls to one wrapper.
When the cursor names a direct call, seed the first visit with that call's checked callback arguments.
Use the same frame in the visited key. The hover range already identifies the supplying call.
Start without enclosing local bindings: a caller parameter or an unproven local stays unresolved.
At a declaration there is no supplying call. A resolved callback without a witness does not prove absence.
Only seed frames after a successful semantic check.
Search for blocking and filesystem declarations in the same queue. Keep each first witness even if the other search reaches the limit.
Show a checked filesystem exclusion as a proof. Never infer one from a missing path.
Skip generated code in hover.
For an omitted argument, show the call that selects the default and the call within the default.
A missing path is unknown.
A known source path can coexist with unchecked or indirect calls. Label a blocking annotation as a declaration.
Include the path, line and column of each visible call site and of the blocking declaration.
Report the compiler's exact line and column in both hover formats, including for large sources.
Read an existing line index or scan the checked source in memory. Rendering never installs a line index.
The response resets its temporary arena allocations while the checked document remains available for later requests.
For legacy clients, show at most three calls as text and say when more exist.
Keep the original card if the explanation does not fit.

Install the language association with the compiler. Editors discover it through LPF without knowing the compiler's name or extensions.

An editor opens a file, but a collection import loads a module. Check the containing module for a file inside a collection.
For a file outside registered collections, check its logical folder as an application module if its `collections.fm`
contains a top-level `#collection` declaration, builds for the selected target and is at most 64 KiB.
Read this file through the source overrides. A folder without this opt-in keeps standalone files isolated.
Register the root module's collection directives before resolving its imports, regardless of the order of its files.
Reject collection directives in imported modules.
Keep the document override, diagnostics and import aliases tied to the exact file. Sibling declarations share the module scope.
Prefer the logical path's collection. If only the canonical path belongs to a collection, load that folder once.
Substitute the logical path at the canonical member's place in the load.
Use the compiler's target selection. A buffer without a disk entry or a file excluded by its build tags still needs its own check.
Never use the first sibling as the active file if the loader did not reach the document.

Hover and definition queries must agree even when two scopes use the same name.
Use the checked file's node bindings before module lookup. The checker gives each local a separate ID and a concrete type.
The local name is a slice of the declaration source. Only report its location when that slice belongs to the queried file.
Resolve these queries on demand so the ordinary diagnostic path pays no indexing cost.

## Module names

The checked import binds a file-local alias to a module. The folder, declared name and alias can all differ.
Resolve the import path as one token, the explicit alias at its declaration and the qualifier before a dot.
Ignore matching text in comments, strings and field names. A checked local takes priority.
Use the same source file for hover and definition. Prefer the module documentation selected by `formula docs`.
Without documentation, show the module path and source file count. Use the built-in summaries for synthetic modules without a source location.
Never resolve an absent or private imported member to an unrelated declaration in the current module.
Keep the import spelling in the signature and the module declaration in the definition range.

## Completion

The selector operand in the checked tree determines the receiver type, even for a call or a chain of fields.
A bare dot can stop parsing. Check a temporary source with a member name at the cursor in that case.
Keep this tree separate from the document and its diagnostics. Reuse its dependency overrides.
Only offsets before the inserted name belong to both.

Only offer a receiver rewrite to a client that requests edit plans. Keep the receiver once, as the first argument.
Use the checker's assignment rules. Take an address only for an lvalue. A qualified module keeps its alias.
Use parameter names as editable arguments, skipping defaults. Tab stops refer to the inserted UTF-8 bytes.
Show only the type or remaining signature beside the label. The first argument already appears in the receiver.
An import belongs to the active file, even when a sibling already imports the module.
Use the checked graph first. Never propose a private declaration from another module.
For an unimported standard module, resolve the library declarations once per provider. Skip procedure bodies.
Parsing still retains the bodies of all imported modules. Give the catalogue its own command arena
so a library that fits a normal check can also supply completions. Destroy the program before releasing
the arena, immediately on failure or at provider shutdown after a successful build.
Emit one import per eligible folder in walk order. A child can separate two files in its parent.
Use the walker's relative path. A quote or line break in a folder can change the generated source.
Discard the catalogue on unsafe paths, read failures or allocation failures. Keep declaration diagnostics local to the library.
Type IDs belong to one program. Only built-in IDs transfer directly between the document and the library.
Resolve a named type by its module path and declaration name before comparing it in the library checker.

## Deferred actions

The scoped action protocol uses capability bits 10 and 11. Retire bits 8 and 9:
the old payloads cannot describe action scopes or parameter presence.
Keep the transport version unchanged. The other messages have the same layout.

The list describes each action and its parameter schema. Resolve an action against the snapshot that produced its handle.
Store a bounded table of match keys, not borrowed pointers. Rebind only the selected
match after checking the snapshot. Do not list unrelated actions again.
The list and resolve requests occupy different query slots. A newer request supersedes only requests in its own slot.
The transport borrows validated records from the copied payload. It never keeps views of the shared ring.
An action result carries either a complete edit plan or parameter errors. The host checks all document revisions before it applies any edit.
The workspace capability allows an edit plan to name other open documents. Both peers must negotiate actions before they negotiate workspace edits.
Check the declared destination limit before calling the shared [action producer](analyzers.md#repetition-and-destinations).
A document-only host must reject a workspace destination, even for one occurrence.
Offer it only for synchronized documents in the same project. Check the original graph
against open buffers, including unsaved dependencies. Bind the plan to file identities
and revisions. Reject aliases, unknown targets, stale text and conflicts. Check all
proposed sources together before sending any edits. Fix All stays in the query document.
The host owns the transaction and grouped undo. The provider never saves a file.

## Discovering rename targets

Only peers with actions and workspace edits can negotiate bit 12. Mark an occurrence
that needs discovery with bit 8 of the scope word. Keep document Fix All local.
The host supplies an explicit synchronized entry. Checking the active file alone
misses callers when the cursor is on an imported declaration. Use the canonical
Hello root for paths, independently of permission to execute project code.

Discover without running code or loading packs. Check the entry with synchronized
sources over disk. Require a proven declaration and bound uses. Return only the
other files that need edits, in stable order, relative to the root. Reject ambiguous
identities, aliases, read-only destinations and paths outside the root.

Keep one pending discovery per connection. Both phases share resolve slot 8.
Cancel, replacement, a new list, close, root change or unrelated mutation drops it.
Only the expected file openings with identical contents can add identities.
Consume the discovery once. Bind the ordered revisions, then check the graph,
contents, declaration and uses again. Check the proposed name and all edits together
to catch shadowing. A field error has no edits. A stale snapshot has no partial plan.
