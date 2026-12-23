# Typed services

## Decision and first consumers

Use B and C together. A trailing `#requires` declares the permitted service set.
Omitting it asks the checker to infer the set. `#requires()` forbids any unsatisfied need.
Keep inferred needs visible on public procedures too. A separate attribute spelling adds no information.

FMDB must survive failure between writing a suffix and publishing its last word.
Today, changing a clock or a disk at an application root cannot redirect a deeply nested direct OS call.
Module parameters can select a type at import time. They cannot select two state instances in adjacent lexical blocks.
A context field can carry state but cannot prove that every caller supplied a service.
A global registry would also leak state between tests. Keep interface, instance, scope and effects separate.

The examples below describe the target language. They are design cases until matching tests run.
Keep the qualification branch independent. Record unsupported cases explicitly.

## Operations, state and selection

```formula
Clock :: interface {
    now        :: proc() -> Timestamp
    monotonic  :: proc() -> Duration
    resolution :: proc() -> Duration
}

Filesystem :: interface {
    read   :: proc(path: string, allocator: Allocator) -> ([]u8, Error)
    write  :: proc(path: string, data: []u8) -> Error
    remove :: proc(path: string) -> Error
    exists :: proc(path: string) -> bool
}

Random :: interface {
    fill :: proc(destination: []u8) -> Error
}

Fixed_Clock :: struct { timestamp: Timestamp }
now :: proc(clock: ^Fixed_Clock) -> Timestamp { return clock.timestamp }
```

The fixed clock example shows one operation. Check every required operation, receiver, argument,
result, calling convention and effect bound before admitting a provider. Resolve names in the provider's defining module.
Use a declaration identity for a service. Structural matching selects implementations.
Two interfaces with identical operations can still represent distinct needs.
Resolve qualified names and imports before inference. Diagnose ambiguous or shadowed service names at the use.

```formula
save_document :: proc(path: string, document: Document) -> Error
    #requires(Filesystem, Clock)
{
    timestamp := clock.now()
    data := serialize(document, timestamp)
    return filesystem.write(path, data)
}

main :: proc() {
    disk: Linux_Filesystem
    clock_source: System_Clock
    #provide {
        Filesystem = &disk,
        Clock = &clock_source,
    } {
        application.run()
    }
}
```

A provider expression runs once in source order in the outer environment.
Reject duplicate bindings in one block. The nearest binding wins. Restore the outer environment on every exit,
including early return, loop exits and deferred calls. Execute a defer with its lexical providers.
The owner retains state. Do not copy an allocator, lock or transaction into a hidden global.
A type-level interface carries no runtime data. An erased provider explicitly carries a table of procedures and a state pointer.
Use this form for plugins, virtual mounts, audio devices, remote connections and renderer selection.
Check its operation signatures and effect bounds at construction. Preserve dynamic dispatch when the target is unknown.

## Inference, effects and identity

Record operations and call sites after overload resolution. Include defaults, operators, specializations, generated calls and callbacks.
An omitted ordinary argument evaluates its default in the caller's provider scope.
The expression keeps its declaration's name resolution.
Key a direct call inside the default by both its expression and the first call that omitted an argument.
Nested defaults keep that omission site. Use it for effects and call inspection.
Resolve a direct service operation with that key even if the implementation needs no hidden receivers.
Use the selected implementation to check effects, context and the borrow of provider state.
Propagate incoming context on this edge only when the operation runs without a local context.
Check forwarded worker state using the arguments at the default expression.
An explicit argument adds no edges from the default.
Qualify nested omissions with a dynamic Reader backed by the standard slice reader.
Request one byte per omission and keep the count and error from the operation.
Check two instances of the same state type and a failing callback in nested scopes.
An explicit argument must leave the reader position unchanged and work under `#requires()` without a provider.
Run the same fixture from text and portable FMDB. Compare the executable bytes and service reports.
Initialize inspection with the host target before parsing options, as for a build.
Otherwise a Windows capture rejects the implicit Linux target, and text inspection can select different declarations.
An explicit target still selects that target and must match the capture.
The reader regression failed under Wine with the Windows driver from `226ea74f` at inspection of `reader.fms`.
With the host default, both modes returned 42 from text and FMDB on Linux and under Wine.
For `examples/service_dispatch`, native Windows captures under Wine also matched the text reports and executables at one and sixteen threads.
Keep local provider blocks outside default specialization.
Operation signatures cannot declare defaults.
Expansion bodies and result defaults keep their existing specialization rules.
Reject a dependent procedure where it becomes an escaping value, including in a folded record default.
A matching callback signature alone says nothing about reachability. An ordinary callback never receives hidden provider arguments.
For each call, propagate the callee's needs minus the bindings covering that edge. Include the provider's own needs.
Solve recursive groups to a fixed point with an explicit work list. Reject circular provider construction.
An annotation bounds the inferred set. Preserve the declared contract at public boundaries.
At an executable root, report the first missing provider with a stable path:

```text
application.run requires Network
  application.run -> synchronize_documents -> download_document -> network.request
  No provider for Network is available in this scope.
```

Check negative effects after binding. A disk write can block. An in-memory write can allocate.
Give each planned variant its own effect and context state before publishing its symbol.
Copy local facts from the source body and propagate calls along selected edges only.
Use the published symbol for entry guards and reachability so a sibling callback cannot change a pure call.
A static read can avoid both. A remote filesystem can use a network.
A missing effect summary for a foreign call or an indirect call prevents a proof.
Never infer purity from the absence of one effect.

```formula
@(no_blocking, no_filesystem, no_network)
render_frame :: proc(window: ^Window) {
    render_sidebar(window)
    render_documents(window)
    render_status(window)
}
```

Explain a violation through `render_frame -> render_documents -> document_icon -> load_thumbnail -> filesystem.read`.
Name the selected provider, operation, forbidden effect and source locations. Test opaque calls too.

Specialize on procedure identity, generic arguments, relevant options and the ordered provider types actually needed.
Pass state separately. Two fixed dates must share code. A changed network provider must leave rendering and saving intact.
If a selected operation needs another receiver, propagate the new need over the concrete call edges.
Split a provisional variant only when incoming environments differ on a needed type. Repeat until the required slots agree.
After planning entry points, check for uncovered service calls. A disconnected recursive group has no first caller.
Try its procedures with empty requirements as roots. Delay a missing-provider diagnostic until all reachable bindings are known.
For example, a calendar that reads a clock needs both slots. A calendar that stores its date needs no clock slot.
With three choices per service, render needs at most three clock variants, save nine clock/disk pairs and sync three network variants.
An independent function has one body even with five services and 243 combinations at the root.
Lower static operations to ordinary direct calls before optimization. Keep service policy out of backends.
Compare IR, relocations and instructions with a hand-wired equivalent. Check that Modus pays nothing for unused services.
Use [the dispatch fixture](../../../tests/data/service_dispatch_cost.fm) to separate the cost of choosing a provider
from the cost of an indirect call. Keep both choices in the same executable. Prevent inlining at the sampled boundary.
Compare each path with its explicit equivalent and keep the context guard on both indirect paths.

### Dispatch measurements

On Linux AMD64, compiler `ad2f948e` built the fixture with `--release --cache never`.
One and sixteen compiler threads produced identical executables (SHA-256 `8dae876cf6fc126fa76f6600b99ed5e9e85d6580f5320d16d4a04cb9e31a6bc9`).
Each process printed 7,000,000 after one million calls. Run on CPU 6 with `perf stat -e instructions:u`.
The order was `a b c d d c b a` twice. Counts include process startup, mode selection and output.

| Argument | Path | Sampled procedure bytes | User instructions, min–max |
|---|---|---:|---:|
| a | Static service | 15 | 16,001,875–16,001,877 |
| b | Explicit pointer | 15 | 16,001,877–16,001,878 |
| c | Scoped carrier | 84 | 33,001,894–33,001,898 |
| d | Explicit callback pair | 84 | 33,001,894–33,001,901 |

Both static bodies read the value once and return without a call.
Both indirect bodies check the context, load the pair and call the callback through a register.
The measurements compare these four paths only. They do not measure scheduling or elapsed time.

### Named carrier qualification

Mode `e` binds a named local pair. On Linux AMD64, one and sixteen compiler threads produced the same release fixture
(SHA-256 `f05bca0cce7ff3954cfbadaa0d405017a8c5515506647bd04f46a4cd76fd08cf`).
On core 4, run `a b c d e e d c b a` twice with the same counter as above.
All twenty runs printed 7,000,000. The temporary and named carriers shared one 84-byte specialization.
The temporary used 33,314,751–33,314,756 user instructions and the named carrier used 33,314,760–33,314,766.
These process totals include different mode selection branches.

The reader fixture reuses one pair after a nested binding selects a second reader or a failure.
With the text removed, portable FMDB builds matched text executables in each mode at one and sixteen threads.
All eight runs returned 42 and all service reports matched.
Activating a callback write or a carrier copy by changing one integer must fail with E6456.
The diagnostic must match the text location and message. A rejected edit must preserve every byte of the database.

### Factory qualification

The reader now constructs two carriers with one private factory. The caller owns both slice readers.
The eight Linux runs still returned 42 with identical service reports and identical executable bytes within each build mode.
After removing the source, activate each invalid operation with a checked database edit:
write the callback, copy the carrier, return a factory-local address, pass a pointer alias or call a procedure variable.
Each edit produced the same E6456 location and message as text and left the database unchanged.
A subsequent edit on the original generation added a third reader. The executable matched the text build and returned 43.

The clock example uses a thunk specialized with `#bake_arguments`. Linux and Wine returned 31 for the manual clock and 21 for the other three modes.
The multi-module fixture places factories both before and after the caller in file order.
The stale database test used the checker from `3d0d9bec` with the parser from `194e4274` in a separate archive.

Mode `f` of the dispatch fixture constructs a carrier through a factory before the loop.
On Linux AMD64, the one-thread and sixteen-thread release images matched
(SHA-256 `0f3e202255d5aac76795bd13747be232b20128675117747c7b5eaef1fb1fb176`).
Two passes of `a b c d e f f e d c b a` on core 4 gave 7,000,000 in all 24 runs.
Modes `c`, `e` and `f` shared one 84-byte specialization. Mode `f` used 33,314,681–33,314,686 user instructions.
This measures one construction and one million calls. It does not isolate construction time.

## Lifetime and tasks

Borrow scoped state through synchronous calls. Reject a pointer, closure or task that can outlive the binding.
An erased carrier has a separate proof for its scope and for its selected callbacks.
Keep the address and thunk paired in a temporary at the binding site or in one initializer of a direct local variable.
For a named carrier, require the initializer to precede every binding in the same or a nested lexical statement list.
Require the owner's direct local declaration to precede the initializer and enclose it in the same procedure.
Check the selected compile-time branch in source order. A declaration under a deferred statement cannot initialize a carrier for the enclosing list.
Use direct declarations in blocks and switch cases. Do not infer this order across control headers or detached generated code.
Use checked local identities for both declarations. A shadowing name does not change an existing pair.
Only the address of the named carrier can appear in a provider binding, including either arm of a ternary.
No other use of the carrier is allowed. This includes writes, field access, aliases and captures.
A named carrier can also start with a direct positional call to a module-private factory from the carrier's module.
The factory takes one ordinary concrete state pointer and has one unnamed carrier value result. It uses the contextless ABI.
Its only statement returns the positional pair of `rawptr(state)` and a statically known thunk.
The thunk can be a checked `#bake_arguments` specialization. Its concrete pointer type must match the factory parameter.
The erased address must come from the factory parameter. The call must pass the address of an earlier direct local owner.
Check the owner at each call and check the same target borrow as for an inline pair.
Only a named carrier initializer that passes this proof can call the factory. Reject aliases, procedure values and indirect calls.
Index factories by checked declaration identity before walking files. A shared procedure type gives no proof for another declaration or expression.
The thunk restores only the concrete pointer type of the pair. Check its target with the same borrow proof used for a temporary.
Match the dispatcher, callback and concrete target on every parameter after the receiver. Require ordinary parameters with exact types.
Prove forwarding from checked parameter identities in source order. Reject named arguments, argument transformations and implicit arguments in the forwarding calls.
Match every result by position and exact type. Require the dispatcher and thunk to return the checked call directly as their only statement.
Check the concrete receiver's lifetime across every result. Reject an escape even when an earlier result copies only scalar data.
The operation parameters remain explicit caller values.
Do not treat a string note or a procedure signature alone as evidence that a callback does not retain state.
Register marked types with their declarations. Index proofs by carrier type and dispatcher identity before walking checked files.
The carrier proof walks each checked file independently of the number of carrier types. Skip that proof when the registration list is empty.
Test returns, stores, aliases, nested scopes, callbacks, cancellation and all exit paths.
Share immutable clocks and explicitly synchronized loggers. Recreate thread-local scratch allocators.
Transfer exclusive transactions only with explicit ownership. Reject window access on a different thread.
Require a proven join or owned transfer before a task can escape. An unknown lifetime prevents borrowing.
Keep these checks local to service state; a general ownership system is a separate decision.
Start borrow analysis at the receiver of each selected operation, including targets known only after specialization.
Follow local aliases to a fixed point. Check each direct helper once per borrowed argument position, including recursive groups.
An opaque callee cannot prove that the argument stays local. A scalar field read carries no borrow.
The checked byte-slice copy primitive consumes both views synchronously. It moves only byte values and returns a count.
Keep copies of references outside this rule. Resolve the builtin symbol before applying it, since a module can declare its own copy procedure.
Use the standard slice reader for the dynamic read example. It can copy the unread prefix without exposing a raw address.
Use the same primitive for a slice writer. Preserve overlap semantics and report the exact prefix written on a short write.

Check a worker handoff from the storage that supplies its checked provider binding. A copied payload
can still carry an address. A bounded group finishes all started callbacks even when a native wait
fails. Use that guarantee only for the checked standard task group and only while its slots and
payload origins are known. Allow concurrent loans of one origin only when its operations prove
read-only access or use checked typed atomics. Do not copy a thread-local address to a worker.
Writing a scalar literal into a worker's local value does not introduce a borrowed address.
Still invalidate alias and slot proofs on every write.
The first check accepts a fixed list of task slots and direct forwarding of a payload. It refuses
opaque task lists and callbacks that can carry provider state. A raw or managed worker does not
give the checker this completion proof. A successful wait on one branch does not cover the
failure branch. The checker does not infer a lock protocol or an ownership transfer.
Resolve thread entry points by their checked declaration and index their specializations once.
A procedure value grants the task-group completion guarantee only if the checker resolves its
target. Follow long local alias chains and verify nested payloads without using the native stack.

The exact standard declaration of `task_transfer` marks an explicit transfer. It is not a procedure
value, a compile-time operation, or an identity rule that applies to procedures with the same type.
Queue the proof from checked calls to that declaration. Do not walk bodies for the transfer proof
when no call names the marker. Reject any marker call without a proof, even without service bindings.

Give each transferred slot a direct address of an earlier local value in the procedure body.
Require the existing payload layout and worker lifetime proofs. Use the checked worker signature
and provider receiver type to match the value to its worker.
Initialize a direct local fixed array of named task slots and submit its full slice in the next statement.
Require each callback in that array to have a known target or to be nil.
Use a direct call to the standard group as a local initializer, a discarded result or an if condition.
Do not admit a transfer in a loop, a deferred statement or a procedure with nested procedure declarations.
The value has no other use, including a second transfer, a loan, an address, or a capture.
The slot array has one use for submission. After submission, only scalar reads of its result fields are allowed.
This proof makes the transfer unconditional at the marker. A failed submission, cancellation or join
does not give the state back to the caller. A group without a marker keeps the ordinary loan rules.

### Transfer qualification

The [PNG header example](../../../examples/service_task_transfer/README.md) transfers two independent 33-byte headers.
The worker reads through a service and calls the standard PNG decoder. The caller observes only the group result and slot errors.
Debug and release builds from text and a portable database at one and sixteen threads agreed on reports and bytes within each mode.
Each build accepted two repository images and returned 6 for a corrupt header. A short read returned 10 before submission.
The group reported 6 in all 192 runs with one or both checksums damaged.

The [revision fixture](../../../tests/fixtures/service_transfer_revision.fm) keeps the transfer site and worker signature unchanged.
Changing only the receiver type or only the state type invalidates the proof, even with identical layouts.
A pointer field also prevents transfer when both types agree. Each rejection matched the text diagnostic and preserved the database bytes.
Changing both types to the same eligible replacement then selected the new operation and returned 43 instead of 42.
The reopened database and fresh text build produced identical service reports and executables on Linux and under Wine.

Seven rejected edits preserved every database byte and matched text diagnostics.
They covered double transfer of exclusive or shareable state, access after success or failure, reading a slot payload,
and detached submission with or without a service declaration.
The compiler from `74e04b9c` with the marker added to its library could freeze the detached call without a service.
Both inspection and compilation rejected that authenticated generation with E6456 after removing the source.

On Linux AMD64, the release versions with loans and transfers both used 351 bytes for `check_headers` and 176 for the worker.
The caller emitted no call to the marker. The executable retained the marker symbol and grew from 55,144 to 55,200 bytes.
An ABBA comparison on core 4 used the same driver sources from `74e04b9c` and the same library with the unused marker.
At one thread, the baseline and candidate compilers used 16,304.56 and 16,305.18 million user instructions respectively (+0.004%).
All four release builds had SHA-256 `87f73aea647618c3a4bac7c79faaa7fe257ad0f907d90ebecc67ed5e851c0325`.

## Deterministic simulation

Reuse existing OS and allocator operations. Keep platform details in system files.
Tests own their state and allocators. No test consults real time or a host file as a fallback.
Expose generated and recorded test bytes through the same reader. Preserve unused bytes of each generated word
across short reads. Record request boundaries as well as output bytes so replay can detect changed buffering.
Finite recordings end at EOF. Never fill a missing suffix from a generator or a host entropy source.

```formula
@(test)
save_survives_disk_full :: proc(t: ^testing.T) {
    disk := simulated.filesystem()
    disk.capacity = 1024
    #provide { Filesystem = &disk } {
        create_document("document.fms")
        disk.fail_next_write(.No_Space)
        result := save_document("document.fms")
        testing.expect_value(t, result, .No_Space)
        testing.expect(t, document_is_intact())
    }
}
```

Model dirty bytes separately from synchronized bytes. Model directory durability separately from file contents.
Crash at each FMDB publication boundary. Reopen through the real reader and authenticate the parent or complete child.
Include partial writes, failed sync, rename, permissions, deletion, stale writers and recovery after rollback failure.
Keep native integration tests for locking, actual sync and operating system errors.

First record a successful operation trace: open, read, allocate, write twice, synchronize, rename, close.
Replay from the same initial state with one compatible failure at each occurrence.
Preserve arguments, outcome, partial counts, logical time, schedule, seed and failure position.
Qualify operation codes by domain. A clock read and a file open can both have code zero.
Require the domain to match before applying a failure or accepting a replay event.
Reject the first divergent event or an unused suffix during exact replay. A fault run can legitimately take a different cleanup path.
Drive the existing cooperative fiber runtime through a ready-queue selection policy.
Record the ordered fiber identities before each choice. A changed candidate set invalidates replay even if the winner is unchanged.
When no fiber is ready, advance logical time to the earliest sleeper. Reject host descriptor waits in this mode.
Record termination or cancellation separately so a cancelled prefix cannot pass as a completed run.
Record that new path for exact replay. Test operation 147, cleanup and repeated failures without fixed capacity limits.

| Domain | Real provider | Controlled provider |
| --- | --- | --- |
| Files | Native disk | Memory, read-only, quota, short writes and crash |
| Time | Wall and monotonic clocks | Fixed, paused, scaled, manual advance and wall jumps |
| Randomness | Host entropy | Seeded or recorded test inputs, never a production entropy substitute |
| Network | Sockets | Scripted reads, disconnects, delays and recorded responses |
| Processes | OS children | Exit, timeout, early termination and captured streams |
| Environment and stdio | Host variables and terminal | Isolated map and buffers |
| Logging and allocation | Existing logger and allocator | Collector, budgets, counts and precise failures |
| Scheduler | Threads and tasks | Deterministic choices, cancellation and replay |
| Trame | Clipboard, windows, input and audio | Memory clipboard, virtual windows, event trace and audio buffer |

Exercise Linux, Windows and Modus with native providers where available.
Run unit tests in memory, integration tests with temporary files and local peers, and incident replay with recorded inputs.
Run GUI tests headless. Keep application-specific adapters in Trame.

## Source, cache and inspection

Keep syntax in `std:lang`, including directive nodes, formatter, highlighting, stable identities and FMDB round trips.
Keep `src/checker` responsible for requirements, scopes, provider matching, effects and specialization.
Use `src/ir` for lowering, `src/buildcache` for derived answers and `src/inspect` for collection.
Share graph queries through `std:devenv/dependencies`. Keep simulation, fault selection and replay in `std:testing`.
Avoid a second OS API. Extend the existing filesystem, temporal, random, network and process modules at the operation boundary.

Index derived results by revision, declaration, configuration and compiler identity. Never persist process pointers.
Track missing lookups and provider implementation changes. Changing the memory provider invalidates its consumers only.
For a database build, keep the parent semantic index and the machine-code cache alive across provider edits.
Change the operation body and the selected receiver independently. Compare each result with a fresh build.
Require an unchanged sibling to retain reusable answers. Check the call graph as well as the executable.
For AMD64 machine code, skip the checked-body lookup for service instances and callers with selected targets.
The same syntax can bind different operations. Use the lowered argument order to identify the receiver passed at each site.
Include the ordered service and provider declarations, receiver layout and selected target signature in the key.
Use source names and paths. Symbol numbers and generated instance names belong to one build.
Only reuse direct calls that cannot inline. Rebuild each relocation from the current IR.
An operation body edit can then preserve its callers. Keep the existing IR and patch checks on every hit.
Compare every incremental result with fresh diagnostics, reachability and image bytes across undo, branches, merges and reopen.

For a frozen program or FMDB file, require the caller's trusted syntax digest before loading.
Use the build reader and check the recorded syntax with project execution disabled.

Show needs, providers and effects in Structure; paths in Graph; dispatch costs in Perf; changes in History.
For example: `save_document` gains Clock and allocation, loses Network and process startup.
Share selection by identity. Compute on a worker. Expose the same facts to machine-readable inspection:
list disk users, explain a blocking path, find real clocks in tests, network callers, deterministic providers and unknown effects.
Resolve property witnesses and inspection edges from the same checked call site and concrete caller.
Keep the variant identity in the search queue. Display its source declaration name in the path.
Skip the implementation receiver when matching explicit callback arguments to an operation.
Verify full-window captures and keyboard navigation before claiming visual acceptance.

History compares the selected committed revision with its first parent for the selected procedure.
It preserves that procedure's public source identity, even when its name or position changes.
The worker checks both authenticated database prefixes with project execution disabled.
It does this only on request. The window draws the resulting rows and does not check or compare graphs.
Requirements and providers compare by source identity. A missing procedure or missing evidence is separate from a removed requirement or provider.
Requirements reflect the checked receiver set.
Effect transitions preserve unknown and unavailable states.
Let a row with no detail use both text columns for its name.
Keep qualified service and provider labels when they fit. If a module prefix hides an identifier, mark the omitted prefix.
Keep the full labels and compare source identities on the worker. Store the identifier offsets with the labels.
Bound work on each visible label by its pixel width, including labels with long sequences of combining marks.
Align the detail columns when both cells fit. Give unused space to the longer cell.

`formula inspect <root> --services` exports checked static service dispatch as JSON without executing project code.
The `procedures` array links each concrete procedure to its original declaration by report-local ID.
Each receiver names its interface and provider type in ABI order.
The `calls` array links calls to specialized procedures and operations to their checked targets.
The report uses source byte offsets and contains no runtime addresses.
The collector reads the published targets. It does not infer a second service graph or lower the program.

Each concrete procedure also reports its checked effects and context use.
Retain an allocation proof even if no procedure requested a context check. The other facts remain unavailable.
A `proven` fact carries a Boolean value. An `unknown` fact has an unresolved effect path or lacks evidence to distinguish possible allocation from declared allocation.
An `unavailable` fact has no applicable checked data. Templates have no concrete facts.
The effect facts are `blocking`, `allocates`, `requires_active`, `unresolved_callback` and `unchecked_callback`.
They describe the checked contract graph and make no claim about effects outside that graph.
The context facts are `abi_has_context`, `uses_context`, `pushes_lexical_context` and `calls_indirect_context`.
A lexical push comes from `push_context` or context assignment in the checked body.
The checker records which checks ran; the collector does not interpret an uncomputed bit as false.

The Workbench worker collects service facts during the existing graph check.
It maps declarations and call sites to public source identities, including relocated occurrences.
Generated code without a matching source node keeps its source location when one is known.
Views share selection by declaration and occurrence. A call occurrence can have several concrete targets.
The worker publishes immutable ranges for each declaration and variant. It writes no service facts to FMDB.
When the program has no service requirements, the worker skips collection.
In Structure, split the symbol list only when the selected declaration has checked service facts.
Page through concrete variants and show incoming requirements separately from bindings created by the body.
Reset the variant on a new projection. A variant index has no meaning in another revision.
For each concrete call, Graph shows one shortest path to a service operation.
The worker walks incoming edges from operations in breadth-first order. A cycle cannot enqueue a variant twice.
Keep the source occurrence and provider identity even when Focus hides the destination.

[Test selection](../infrastructure/tests_as_code.md#selecting-tests-after-a-service-implementation-changes)
uses the concrete call graph from both checked snapshots. It includes a provider body even when the test names only
the interface and the provider type. If the inputs or edges cannot be verified, run every test in the file.

## Use the compiler on itself

Run the same service queries over the driver, checker and standard library. Explain concrete host paths before changing them.
Start with compiler file loading, diagnostics, time measurement and FMDB publication. Replace one dependency at a time.
Keep an injected source reader inside the existing closed source table. Its paths remain the only input names.
Use the ordinary loader for import resolution and diagnostics. Read in source order so a fault position is reproducible.
Keep file I/O dispatch outside token and node processing.
Keep the seed able to compile the primary compiler before using new syntax there.
Bind the benchmark clock once at the entry of the headless source worker.
Keep the signed nanosecond result: zero is a valid sample and negative readings indicate failure.
Use a scripted provider to verify elapsed time without relying on the host scheduler.
Use the injected measurement clock for build phases, checker passes and procedure generation.
Borrow the state and reader through `Check_Steps` only during the synchronous checker call.
Take one reading at each transition and share it between the adjacent passes.
Skip detail readings when no sink subscribes to them.
For generation details, lend the same clock to the backend for the synchronous emission call.
Generate in series during this loan so the mutable clock has one reader. Keep the configured thread count.
Without a loan, keep native generation and profiling on their existing paths.
Start and end each measured procedure with one reading each. Assembly has no internal boundaries.
For IR parts, also read the clock after lowering, optimization and legalization, and register allocation.
Use the same reading to end one part and start the next. Report legalizing a debug build and keep intervals of zero length.
Mark emitted spans explicitly because zero is a valid start and end.
Let a measurement sink compare the actual image with an ordinary build through the existing artifact writer.
Use the logical name `measure` when a writer is bound. Never create or remove a host file for this output.
Keep the byte count local to the measurement. A short write fails the generation phase.
Test a failed source read, a failed output write and a fixed clock through real compiler entry points.
Route final artifacts through a synchronous writer. The writer borrows each image only for the call.
Check the byte count before reporting success. Report the first image size even if a debug annex follows.
An injected writer bypasses native output caches and rejects system linking and impure scripts.
This boundary covers the final artifacts only. Source reads and project execution have separate policies.
Separate deterministic compilation from measurement and logging. Compare produced images and diagnostics against native providers.
Check the standard library for accidental host calls in pure data operations and add regressions for each corrected path.
Require identical self-hosted generations and check that service-free procedures retain their ABI and instruction counts.

### Injected checker clock qualification

On 2026-12-23, a sink subscribed only to checker passes while measuring the real driver.
At `5e5de6d8` it received no passes and the injected clock recorded no reads.
At `e2234cd9`, debug and release callers each recorded 15 passes with 16 readings at both one and sixteen threads.
The first boundary was zero. Each step lasted seven scripted nanoseconds.
Native traces retained the same 15 ordered steps inside the check phase.
The release driver matched byte for byte at one and sixteen threads after the cold bootstrap.

The Windows source provider fixture used host separators in a table that requires normalized paths.
At `acb22fc8` the fixture normalizes its paths before binding them. The checker still rejects noncanonical paths.
Thirteen Linux suites and nine Windows suites under Wine passed in debug and release.

### Injected generation clock qualification

On 2026-12-23, a scripted clock advanced seven nanoseconds per read during a measurement of `src/driver`.
The sink requested checker passes, procedures and procedure parts. It rejected any use of its own clock.
At `12d4f838`, only the 15 checker passes appeared. At `dab47aeb`, the sink also received generation details.

| Source | Passes | Procedures | Parts | Clock reads |
| --- | ---: | ---: | ---: | ---: |
| Services `dab47aeb` | 15 | 10,308 | 41,232 | 51,556 |
| Services with RC1 `2bd43c70` | 15 | 10,412 | 41,648 | 52,076 |

For each source, all four ordered event streams matched byte for byte across debug and release at one and sixteen configured threads.
Injected detail collection used a single generation worker. Native traces on the services driver showed one and sixteen generation workers respectively.
For each source and mode, the two measured images matched both ordinary builds byte for byte.
The release image also matched the self-hosted compiler. The scripted intervals test event boundaries and do not measure throughput.

The focused fixture included an assembly procedure and a chain of service calls. It checked the read count, zero times and a short image write.
Nineteen Linux suites and fourteen Windows suites under Wine passed in both modes.
The isolated archive with RC1 passed all 43 steps in 7 minutes 3 seconds, including the sixteen determinism steps.
The archive kept the services tab and classified service interfaces in the shared declaration predicate.
No later RC1 changes are part of this result.

## Delivery order and acceptance

1. Bind real and simulated clocks and files using current constructs. Prove that two instances never share state.
2. Drive FMDB through fault injection and replay. Verify durable bytes through the real reader.
3. Infer transitive needs and check explicit `#requires` boundaries. Include recursion and indirect calls.
4. Bind `#provide`, specialize direct calls and preserve explicit dynamic providers. Compare hand-written code.
5. Check provider effects against a real frame path and report the full chain.
6. Reject scope escapes, unsound transfers and thread violations. Cover cancellation and joins.
7. Exercise network, processes, environment, streams, logging, allocation, scheduling and Trame providers.
8. Verify text and FMDB parity, incremental reuse, inspection and all four views on real projects.

For each slice keep a failing case, a positive consumer, independent tests, reference updates and a changelog fragment.
Before integration verify cold bootstrap, debug and release fixed points, one and sixteen threads, cross-target builds,
the full suite and the speed budget on a reserved host. Separate measured results from design targets.
The initial estimate covers 12,100–25,200 production lines, 7,000–15,000 test lines and 1,000–2,000 documentation lines.
These ranges express uncertainty. They set no code quota.
