# Implementing checked properties

**Development branch.** Each section describes a target. The following limits apply to the first implementation:

- `formula explain root module.name blocking` reports a shortest known path. A missing path gives `unknown`.
  A witness proves presence, not full coverage. Report the limits of the source walk even on early success.
  Keep the call that selects a default and the expression that runs in its place as two source locations.
  Attach the selection to the edge so the extra location cannot change the shortest path.
  Resolve callback calls with the same evidence as the contract checker. A mutable local is not a fixed target.
  Hover can spend one additional walk of at most 256 nodes on local bindings, shared across the query.
  [LPF](../features/lpf.md) adds bounded positive source paths across the checked imports. It visits at most 256 body nodes.
- `formula explain root module.name errors` follows a final enum result with a named zero.
  An unresolved return widens the result to all named failures. No inferred result changes the public signature.
- The phase C proof uses dominating guards on the same SSA operands for element and slice checks.
- [Scoped services](../features/context.md#scoped-services-direct-call-experiment) specialize direct calls from tests or `main`.
  Bindings replace all marked operations of a module. Message-driven workspaces reject bindings.
- [Test reuse](tests_as_code.md) reports exclusions for each image. The runner still executes every test.
- [A2012](../features/analyzers.md) checks local views of fixed and growing arenas on request. It follows proven origins through direct calls.
- [Diff and impact](../features/command_line.md) use checked declarations and references.
  Indirect calls, generic instances, aliases and generated code can make coverage partial.
  Diff compares declared contracts and positive evidence for blocking, allocation and active-state requirements.

Use the [source examples](../features/program_properties.md) as the interface.
The [review cases](../features/program_properties_review.md) constrain the design. This file records where each decision belongs and why.
Paths start at the repository root. Existing procedures have file references. Record layouts below describe proposed data, not existing APIs.

## Scope of the first implementation

| Area | Smallest useful result | Stop before |
|---|---|---|
| Effects | Recover a known transitive blocking path | A negative guarantee with incomplete runtime edges |
| Queries | Explain that path by CLI and hover | Persistent graph storage or a new wire message |
| Lengths | Compare early removal with the current late pass on ordinary guards | Parsing `requires` |
| Services | Bind two providers through direct calls in an isolated test root | General callback capture or task inheritance |
| Tests | Explain why an actual harness cannot reuse results | Reading or publishing a cached pass |
| Arenas | Warn on a proven use after a fixed or growing arena reset | Inferring arbitrary allocator or pointer lifetimes |
| Errors | List possible failures from one last-result enum | Enforcing public ceilings or deleting code |
| Diff | Compare two supplied roots and print one impact path | Git manipulation, merge or build invalidation |

These are separate experiments. In particular, do not implement a general analysis framework before trying the guard optimization.
Only the service experiment needs new source syntax. It has a separate bootstrap decision below.

## Who owns a fact?

- **Checked body:** identify a concrete procedure by its resolved symbol within one program. Include the selected provider instance when applicable.
  An occurrence has a file, syntax node and role. A call in a default argument belongs to the caller that omitted the argument.
  A source location alone cannot distinguish two instances of one generic body.
- **Evidence:** keep the operation, source occurrence and reason for uncertainty. Distinguish unchecked, proven present, proven absent and incomplete.
  For a property with a known witness and a gap, retain both. The witness proves presence; the gap forbids an exhaustive list.
  A declaration is a trusted boundary, not a reconstruction of its implementation.
- **Ownership:** keep committed summaries in the checked program only while a consumer needs them. Allocate the work queue and path search separately.
  Lowering facts use the current procedure arena. CLI results and editor replies own copied strings and spans.
  Never persist a symbol ID, arena address or a pointer to a worker's program.
- **Failure:** a resource failure during mandatory checking fails the check. It cannot grant permission.
  A query can report incomplete coverage. An optional optimization emits the original operations when evidence runs out.
  Keep compiler allocation failures distinct from analysis limits. Never turn either into an empty set.

### Publication across checker paths

`src/checker/pass4.fm` runs `check_contracts` after deferred layout and before `check_context_closure`.
`src/checker/workspace_results.fm` also calls `check_program`. The message path in `src/checker/workspace.fm`
rechecks waiting bodies separately. Before `f6614316` it skipped contract checks. The regression in `tests/workspace_contracts.fm`
requires E5416 on both the original blocking call and a replacement through a helper. An empty replacement clears the error.

Use one finalization operation at the two closure sites, once per completed body generation. Do not call it on every message.
Finish pending symbols, resolve provider bindings when present, check contracts, then compute context closure and import guards.
Preserve existing error ordering. Where the workspace has more waves, discard affected experimental summaries and recompute from committed bodies.
Do not release executable code for a changed body under stale contracts. A modification after a consumed generation remains subject to existing modification windows.

For the initial query, read final bindings. Only experiment with worker collection after establishing an oracle.
In `check_single_proc_body`, stage candidate edges privately. Publish with the committed result after `commit_pass4_proc_pending` resolves IDs.
A retry, failed speculative check, discarded expansion or `workspace_apply_body_replace` must not append a second copy.
A worker result with no calls replaces the old edge list with an empty list. Merge in stable body order, not worker order.
Compare the two collectors on the same committed bodies. Reject the replacement if any target, call role or span differs.

`#run` can ask for code before ordinary finalization. Do not assume a final program graph exists there.
For the service prototype reject a compile-time call entering a binding before interpretation, with its source location.
Keep ordinary compile-time code working. Editor checks must never execute project code to complete an answer.

## 1. Effects: edges, transfer and diagnostics

**Integration.** `src/checker/contracts.fm:check_contracts` gates work by declaration flags. In `src/checker/effect_contracts.fm`,
`check_effect_contracts` can return before collecting calls. Its temporary `Effect_Source` and `Effect_Call` storage expires.
`Program.contract_effects` also drives `src/ir/lower.fm` and `src/codegen/reachability.fm`. A query must not toggle runtime instrumentation.

For a query with no observer in the program, collect only the requested reachable subgraph into query storage.
For a mandatory check, retain the existing demand gate. Do not put an extra record in every syntax node.
Keep declaration flags separate from inferred masks. In particular, `requires_active` stops at a supplier; blocking does not.
Allocation through an unknown target stays conservative for `#no_alloc`. Symbol zero is not a real callee.

| Checked construct | Edge owner and destination |
|---|---|
| Direct, overloaded or aliased call | Current body to the resolved concrete target, not the spelling |
| Expansion | Emitted calls belong to the enclosing execution, not a second invocation of the template |
| Deferred call | Enclosing body to cleanup, including error-only cleanup as a possible path |
| Closure literal | Creation evaluates captures; its body belongs to the closure target |
| Indirect call | Read a checked constant, literal, or unmodified local copy. Keep the call signature for defaults and arguments. |
| Skipped body, runtime hook or unclassified foreign operation | Record the gap at the use unless a trusted summary applies |
| Compile-time-only expression or rejected speculative branch | No runtime edge |
| Bound service | Caller to selected provider; record the original operation as explanatory metadata |

Start with the existing walk as evidence for **positive source paths**. It does not cover this entire table.
The checker exposes the resolved effect target separately from the binding used for lowering.
Resolve local copies only while their initializers and uses prove one target for the entire body.
A write, borrowed storage, or a reference capture invalidates that proof. Stop at unsupported expressions and analysis limits.
Follow the selected body of a baked procedure. For a known closure adapter, follow the procedure it wraps.
An unresolved call without a context ABI cannot use the callback entry check.
Reject that path at a nonblocking boundary. Guard context-bearing wrappers that can enter it through dynamic dispatch.
Keep this reason distinct from declared blocking. The analysis does not classify unannotated host behavior or prove a negative property.
For a new strict effect, audit each row against lowering, including generated calls and trap handlers, before reporting absence.
Mark filesystem primitives by declaration, never by module path. Parse new flags in `library/lang/parser/parser.fm`
alongside `attribute_contracts`; validate conflicts in `contracts.fm`. Do not widen whole-program records to support one flag.

For each body, seed declared bits and local gaps. Queue new bits and propagate the difference along reverse edges.
Apply the destination caller's boundary rule before merging. Queue a caller again only when a bit changes.
With a fixed number of bits the work is bounded by that count times vertices plus edges. Recursion requires no recursive walk.
Do not store a path per bit. Reconstruct one shortest path on demand using section 2.
At a strict boundary prefer a known forbidden operation to an incomplete path. A gap alone reports lack of proof, not a file read.

**Acceptance.** Compare an ordinary build, a workspace with no change, and one that replaces the sole blocking body with a constant.
Only the last loses the path. Reverse the replacement and recover it. Exercise `push_context`, recursion, a generic instance and an unused closure.
No query can change executable bytes. Preserve existing static diagnostics and callback traps in `tests/effect_contracts.fm` and `tests/dynamic_contracts.fm`.

## 2. Property queries: requests and snapshots

**Command registration.** Follow `Find_Options`, the command record, the result wrapper and `execute_options` in `src/commands/commands.fm`.
Use the same registration for `explain`, `diff` and `impact`. Reuse global output, module and target settings.
Use an explicit root and qualified name. Split the declaration from the final separator; resolve the module in that root.
Select a single checked instance or list candidates with their signatures and locations. Never select the first homonym.
Use the restricted editor execution policy by default. A request cannot grant itself access to generated code.

A restricted check can continue past a well-typed assertion whose value depends on blocked compile-time execution.
Keep that assertion unverified in the checked program. Report the gap in text and JSON for each inspection that uses it.
A folded false condition still fails. An invalid condition keeps its diagnostic.
If the checker cannot build a reliable typed program, refuse the inspection at the blocking construct.
Never supply a substitute constant or select a compile-time branch without its value.
Canonicalize the source root before loading imports. Report evidence relative to the root, while keeping module identity.

Build the result from `src/checker/semantic_view.fm` bindings and the committed graph, not rendered diagnostics.
Return subject, property, status, coverage, ordered evidence and gaps. Each evidence step has source path, byte span, caller, target and role.
Use a breadth-first queue, a visited bit per concrete instance and a predecessor edge. Visit outgoing calls in stable source order.
If two edges share a span, order by qualified target and canonical instance arguments. Never order by IDs across builds.
Bound the editor search independently of the CLI. A cut search returns incomplete. Do not truncate before deciding the CLI result.

**Target JSON payload** inside the usual command output. Byte ranges are zero-based, end exclusive. Paths are root relative.

```json
{"subject":"app.frame","property":"blocking","status":"present","coverage":"complete",
 "evidence":[{"caller":"app.frame","target":"app.read_file","role":"call","path":"render.fm","start":80,"end":89}],
 "gaps":[]}
```

This one-edge example uses a direct call, unlike the two-edge source fixture. Coverage names the requested analysis, not whole-program safety.
A known violation is a successful query. Use exit 0 for an answer including an explicit unknown, 1 for a failed check or unresolved subject,
and 2 for invalid command arguments. Keep compiler diagnostics on the existing reporter. Never turn a failed check into an absent property.

**LPF.** Queue the latest hover on the provider. Prepare its snapshot after draining document messages.
Use the restricted checker without rule callbacks. Include the open Formula buffers in the source overrides.
The provider owns one checked program at a time. Root, target and execution policy belong to that program.
Include the synchronized source generation and document revision in its cache identity.

Resolve the exact procedure binding at the cursor. Preserve local and module lookup when no procedure binding exists.
Append bounded evidence to `hover.doc` with source coordinates. Keep the original hover on output overflow.
Keep search data in request scratch storage. Copy the answer into the wire payload before resetting that storage.
Before publication, check the request slot, document revision and overlay revisions again, including while waiting for ring space.
Test an imported edit with the same active document revision, cancellation and a revision published ahead of its document message.

## 3. Lengths: establish the proof before moving it earlier

**Baseline counterexample.** The release IR of the section 3 `decode_word` fixture reloads the same length for every index.
The guard uses `v2`, while the initial bounds use `v14`, `v21`, `v31` and `v41`. A check for equal IDs during lowering misses all four.
Phase C has already forwarded the loads before `opt_bounds_eliminate` runs. All four checks then refer to `v2`, yet survive allocation.
The existing dominating guard rule looks for the index itself on the left. The normalized false edge of `len(data) < 4` has `4` there.

**First implementation: extend the existing bounded guard walk in `src/ir/opt_loops.fm`.**
Keep its single-predecessor, branch-direction and dominance requirements. For ordinary element checks, resolve both operands.
Require a constant nonnegative integer index, a nonnegative constant lower bound and the exact same length on the right.
For normalized `K <= length`, remove the check only if `index < K`. For `K < length`, accept `index <= K`.
Use comparison, not `K + 1`. Never turn a slice endpoint into an element check. Do not infer descriptor equivalence from matching source text.
Use the existing removal and cleanup. No additional pass, traversal, graph or source syntax is needed.

| Input to `formula ir ... --release` | Final `Bounds` before | Observed at `c104dfa4` |
|---|---:|---:|
| `decode_word`, return if length < 4 | 4 | 0 |
| Same accesses, return if length < 3 | 4 | 1, index 3 |
| Same accesses, return if length <= 3 | 4 | 0 |
| Same accesses, no guard | 4 | 4 |
| `library/temporal parse_plain_time`, constant indices 2, 5 and 8 | 3 | 0 |

Baseline: `build/formula` SHA-256 `311ed26b846e1549c8033c19093b450b62c506b70252668db983506fa9a188cc`.
These counts concern the final allocated IR. They do not measure assembly speed or compiler throughput.
Keep an unguarded path at a merge, an unrelated length and a changed descriptor as negative tests.

**Slice endpoints in phase C.** Lowering checks the explicit high endpoint against the source length, then the explicit low endpoint against the high endpoint.
An omitted high endpoint uses the source length for the low check. Equality permits empty slices. A length fact does not prove endpoint order.
The optimizer uses the exact lowered operands, including the actual length load. A capacity, a different descriptor or a load after mutation gives no proof.

The IR encodes an inclusive slice check as `endpoint <u (limit + 1)`. Reuse the bounded dominator walk when the exclusive limit is the exact SSA addition of one.
Prove `endpoint <=u limit` and exclude an all-ones limit, because its increment wraps to zero.
A matching signed guard proves both facts if the endpoint is nonnegative. A matching unsigned guard also needs proof that the limit cannot wrap.
A constant endpoint can use a stronger constant lower bound on the same limit. Use comparisons without incrementing that lower bound.
Keep each unproved check in its original order, with its source place. No call result or merge of unrelated edges establishes a range.

| Procedure, final allocated release IR | Slice checks before | Slice checks after |
|---|---:|---:|
| `library/binary/elf` `parse_header` | 13 | 0 |
| `library/binary/git_pack` `read` | 15 | 13 |
| `library/binary/elf` `parse_program_header`, `parse_section_header`, `program_header_bytes`, `section_header_bytes` | 2 each | 2 each |

**Unsigned range guards.** The four remaining ELF paths receive a boolean phi after inlining `elf_range_within`.
The successful branch selects the only true input. Both comparisons hold on the path to that input.
A proof needs to keep the phi inputs tied to their predecessor edges. Ordinary block dominance over the join loses those facts.

On the same unsigned 64-bit SSA values, first prove `offset <= total`. This makes `total - offset` exact.
Then prove `size <= total - offset`. Both facts imply that `end = offset + size` is exact and `offset <= end <= total`.
This applies to the SSA offset used by the guard and slice, irrespective of how it was computed.
The conversions between `int` and `u64` preserve the 64 bits. The proof uses unsigned comparisons, including on values above `I64_MAX`.

The high check still needs `total < U64_MAX` because its exclusive limit is `total + 1`.
For example, `total = U64_MAX`, `offset = 0` and `size = 0` pass the guards but fail the high check.
A bare slice length load gives no evidence that excludes this bit pattern. See `guarded_wrapping_limit` in `tests/slice_bounds_guards.fm`.
If the exact high check passes first, it excludes `end = U64_MAX`. Then the proven endpoint order also suffices for the low check.
Without that check, prove that `end < U64_MAX` separately or derive it from a proven upper limit below `U64_MAX`.

At `10ba0f84`, duplicating both guards in each caller removed the phi but retained two final release slice checks per caller (8 to 8).
Expressing the helper as a short-circuit conjunction also retained all eight checks. In release, it produced a conjunction of comparisons instead of the phi.
Keep the shared guard. These source forms give no reduction in slice checks.

**Finite choices against a constant limit.** Phase C sees merge values after inlining and load forwarding.
For a 64-bit index or slice endpoint, follow both arms of a select and all inputs of a phi.
Each leaf must be a 64-bit constant below the actual exclusive limit in the unsigned comparison.
Use the limit as encoded in the check. In particular, a wrapped slice limit of zero cannot prove any endpoint safe.
Use a shared visit budget per check so wide joins, repeated inputs and loop cycles cannot grow the work without a bound.
Keep the check if any input is unknown or out of bounds. Leave the choice, its inputs and their effects to ordinary cleanup.

| Procedure, final allocated release IR | Checks before | Checks after |
|---|---:|---:|
| `std:binary/elf.object_file` | 78 | 75 |
| `std:binary/pe.resources_write` | 18 | 17 |
| `std:encoding/json.unescape_string_into` | 19 | 18 |
| `std:encoding/json.write_key` | 7 | 6 |

Both compilers emitted code from the same `d899b015` sources and library, with four workers and the cache disabled for executable builds.
The four procedures together used 272 fewer machine-code bytes in the Linux AMD64 compiler image.
Two million of four million JSON unescapes reached the modified UTF-16 path. The workload retired six million fewer user-mode instructions.

**Measured separately on workhorse.** Compare release compilers at `c4d9ae80` and `c104dfa4` with the same library.
The fixture cycles through `12:34:56`, `23:59:59.125`, `09:10:11` and `00:00:00` for four million calls to `parse_plain_time`.
Check every success and the sum of seconds and nanoseconds (125,000,126,000,000).
On CPU 4, after two warm-up pairs, 24 alternating pairs gave these medians with user-mode hardware counters:

| Metric | Baseline | Candidate |
|---|---:|---:|
| Instructions | 1,020,000,112 | 995,000,111 |
| Branches | 212,000,057 | 203,000,056 |
| Cycles | 210,857,383 | 197,065,234 |
| CPU time | 45.33 ms | 43.23 ms |

On the same CPU, six alternating pairs compiled the same `c104dfa4` driver sources in release mode with one thread and no cache.
The median instruction count changed from 9,678,035,259 to 9,678,299,224. This gives no evidence of a faster compile.
The candidate's one-thread output matched its 16-thread release fixed point. This comparison does not replace the 16-thread speed gate.

**Optional earlier experiment.** Only pursue this if measured work remains before phase C and length identity can be established cheaply.
In `src/ir/lower_stmt.fm:lower_if_chain`, recognize only `if len(s) < K do return ...`
on a by-value ordinary byte slice parameter, with no initializer, alternative, expansion or deferred work in the guard.
Require a nonnegative representable constant and a rejecting branch that terminates. Bind to the actual emitted length operand.
Only after `lower_if_join` seals the join, accept the false edge as its sole reachable predecessor.
The return expression need not be pure: no path through it reaches the successful continuation.

Keep one optional fact for the current straight-line block: block ID, exact length value ID and minimum.
Do not allocate a dominator table. At a new guard replace that fact. Drop it on a block change, descriptor store, address escape,
unknown mutation or cleanup. If lowering reloads the length under a new ID, do not guess equivalence by name.
Count this refusal separately: a large count justifies trying a later SSA point instead of expanding the checker.

In `src/ir/lower_expr.fm`, intercept only the element check just before `lower_bounds_check(lower, idx_64, bound_len, n.token)`.
Keep the index evaluation, conversion, element address and load. Skip only `.Bounds` if the block and length match and
the converted integer is constant in `[0, K)`. Require the original index to be representable without truncation.
Exclude slice endpoints, typed lower bounds, column views, multi-pointers and `#no_bounds_check`.
Leave context classification and default handler reachability unchanged in the first measurement.
A length of four proves index three, not index four. A negative signed index must not become a positive proof through narrowing.

Compare unchanged lowering, fact collection alone and collection plus removal. Instrument only the measurement build.
Record eligible guards, matching length IDs, rejected matches by reason, checks before inlining and survivors after `opt_bounds_eliminate`.
Keep the late pass. Use existing IR pattern tests for the emitted result and run short-input cases in debug, release and `#run`.
If no real reader benefits, stop. Do not change the language to justify a compiler optimization.

**Separate language decision.** If the cross-call case survives, parse one contextual `requires` clause after the results.
Store it in sparse procedure metadata via `attach_procedure_metadata`. Bind the parameter by position, validate the slice type and constant at declaration checking.
Lower one semantic entry check after parameter materialization and before the user body. Preserve the active callback contract checks.
Use one failure location and message across native execution and the interpreter. Reject unsupported targets explicitly until their entry path agrees.
A `requires` violation is never a substitute for returning a parser error. Do not add general `where` refinements as part of this step.

## 4. Services: resolving a binding into code

Read the [source fixture](../features/program_properties.md#4-scoped-service-substitution) before selecting a lowering.
The goal is transitive substitution without a dynamically searched global stack. It is not ambient interception of all host calls.

### Parse and check

1. In `library/lang/parser/parser.fm:parse_statement`, recognize a contextual `provide` followed by a module identifier, `=`,
   a provider module identifier and one parenthesized expression. Keep `provide := x` and `provide(x)` ordinary code.
   Give the statement its own node. Record child traversal, source span, formatting, cloning and name references as for other statements.
   Treat `@(service)` as declaration metadata. Reject it on unsupported declarations rather than silently ignoring the promise.
2. In `src/checker/stmt.fm:check_stmt`, resolve both module imports in the file scope. Follow aliases to module identity.
   Check the argument before entering the new scope. Accept only the direct address of an already initialized local record in the first prototype.
   Match every marked operation against an accessible procedure in the provider. Compare calling form, state pointer, ordered parameter types,
   results and flags. Reject variadics, generic operations, defaults and unsupported ABI forms. Diagnose the binding and point to both declarations.
3. Record the lexical environment as a parent index plus one replacement. Save the parent at block entry, restore it at every exit.
   Record the environment at each direct call and `defer` registration. A statement in an unselected compile-time branch creates no binding.
   Provider operations must become body-check roots even when no source call names them directly. Update the demand walk in `src/checker/pass4.fm`
   before assuming their bodies exist. Check imports and `#if` selection under the current target.
4. Keep default operation declarations as the public interface. Preserve the resolved original symbol for queries and diagnostics.
   Mark the selected target separately. Never rewrite a shared AST call to whichever provider one worker saw first.

### Resolve reachable instances

Start at ordinary entry points with an empty selection. For a body and incoming selection, replay lexical changes at each call site.
Resolve a marked operation in the active selection. With no replacement, call its ordinary body.
With a replacement, select the provider operation and prepend its borrowed state. Pass the current selection on to its internal calls.
A production entry and a test entry can therefore reach different bodies in one build.

Use a work queue over reachable pairs, not all combinations of imported providers. Intern a provisional pair before following recursive calls.
A provider cycle through the operation it supplies is an error. Check cycles in the selected operation graph, including ordinary helper paths.
An ordinary recursive helper that does not reenter a supplied operation is legal.
For each pair compute incoming state requirements by union: include each consumed provider not bound locally at that site.
Propagate until stable, subtracting local shadows at each edge. Merge equivalent pairs by original concrete symbol and the ordered required provider identities.
Never merge distinct provider implementations because their signatures match. Never key by state address.
Do not materialize machine bodies before merging. Measure the provisional count too. A large provisional product is a reason to reject this algorithm.

For a call with two states, order hidden arguments by canonical service identity. Map each argument to the nearest lexical state slot or the caller's incoming slot.
Changing only `&time` to `&other_time` changes a call operand, not the code key.
An outer service shadowed for the whole body requires no incoming slot. A defer registered before that shadow can still require one.

### Lower and expose

Represent selected internal instances as compiler-owned procedure identities with distinct call targets and explicit internal parameter layouts.
Do not append provider pointers to exported signatures, procedure values or the shared `Context` layout.
Resolve instances before context closure, effect checking and `src/codegen/reachability.fm:compute_reachable_procs`.
Use the same selected targets for all three and for calls in `src/ir/lower_expr.fm`.
Materialize state pointers in `src/ir/lower.fm` and use the registered environment in `lower_emit_single_defer`.
Check hidden parameter placement as an ordinary internal call, including register exhaustion. An exported entry can bind locally but cannot demand a hidden incoming state.

Restrict the prototype to synchronous native Formula calls. Refuse an unresolved service-dependent indirect call, unknown state escape,
cross-thread transfer, suspension or compile-time entry. Preserve source positions in diagnostics after specialization.
The provider may access its state fields. Reject storing the state address, returning it, capturing it, converting it to a raw pointer or
passing it to another procedure without a checked non-escape summary. This restriction applies to aliases as well.
Do not infer safety from `@(unique)`. No compile-time proof depends on release inlining.

Key reuse must include selected targets, state parameter layout and emitted relocations. Until verified, exclude affected instances from
`src/backend/amd64/procedure_cache.fm` reuse, including callers whose calls are remapped. Test a warm provider swap with identical signatures.
The module cache must observe provider source and options. A cache miss is preferable to a stale binding.
Before broadening the prototype, settle interpreter, alternate backend and bootstrap support. Keep the compiler's own sources readable by the seed.
Test a clean bootstrap before using the syntax in the compiler or its required library subset.

**Stop conditions.** Wrong cleanup order, provider state shared between tests, a reachable host operation on the substituted path,
or an instance count that grows with unrelated bindings blocks adoption. Compare explicit arguments and a runtime context on the same fixture.

### Consumer gate: atomic preference saves

Trame at `095a775f` can test two distinct Linux save failures. In `src/config/config.fm`,
`save_user` calls `write_user_file`, which calls `fsx.write_atomic`. In `src/fsx/fsx_unix.fm`,
`write_over` closes the temporary file before calling `replace`. A failed rename leaves the old file.
A failed `sync_dir` after a successful rename leaves the new file and reports failure.
The callback trial passes two operations through nine declarations to reach these cases.

A service module for rename and directory sync can replace both operations with one local probe.
Keep the default disk operations available. The sync-failure provider must still perform a real rename
through an unmarked procedure. Calling the marked rename from its own provider creates a dispatch cycle.
The current compiler requires both operations in the provider and checks scalar state access.
The trial's probes also read the file and call testing procedures. Those calls need the same dispatch rules.

The static Trame trial binds two single-operation modules. The sync-failure test keeps the real rename.
Both failure providers read the real file to check the order of the operations.
The compiler follows checked calls through defaults, expansion bodies and concrete generic instances.
It preserves the original named arguments and defaults when it adds state parameters.
An unresolved callback can still reach a marked operation. Check compatible Formula targets before keeping the call unchanged.

The Linux debug test image of `src/config` passes all 53 tests, including the two failure paths.
Its service pass visits 1,002 provisional pairs, including the test root. It checks 66 unresolved call sites across 15 callback signatures.
The compiler emits 11 specialized procedures. Five have two extra parameters, and six have one extra parameter.
`save_user` keeps its ordinary three-parameter signature. Its two instances take four and five parameters.
No allocator, formatter or POSIX import receives a specialized signature.

A generic body that itself needs state still cannot be cloned. A shared default or expansion that reaches
the selection is rejected because it has no private copy to rewrite.
Candidate matching assumes a valid typed callback target. It does not model arbitrary addresses from foreign code.

## 5. Test reuse: explain eligibility without suppressing a run

**Actual unit.** `src/commands/test_runner.fm:run_single_test_file` calls `src/commands/test_code.fm:code_test_file_status`.
The latter generates a harness with `src/commands/test_harness.fm:test_harness_source`, destroys the first checked program and can reset its arena.
`run_test_harness` checks a new demand-driven program, prepares a host executable and calls `run_test_executable`.
The [executable cache](tests_as_code.md#reusing-an-executable) can replace emission. It stores no test results.
An eligibility record from the first program cannot describe the second. Its node references can already be invalid.

Add `explain_reuse` to `Test_Options`, not to global compiler options. Carry it with the test job.
When requested, inspect the checked harness after resolving `__fm_test_main` and copy the result before `prog2` is destroyed.
Keep one record per file, target and actual execution mode. Include harness wrappers and test-table order.
Never let a result from debug certify release. A file with only compiler diagnostics or IR patterns has no runtime image.
Report `not applicable` for that file. Keep its checks and failures in normal totals.

**Report algorithm.**

1. Start with `unknown runner`. Inspect the actual reachable startup, wrapper, test and teardown code.
   Classify test-body evidence separately from harness evidence. A literal arithmetic test inside an unclassified harness is still ineligible.
2. Keep the resolved table rows separate from the runner and the dependencies of each test root.
   The rows resolve a dispatch set for the normal runner. They do not prove which tests run or resolve other callbacks.
   If the normal runner has a name filter, use it to select details from that table. Keep the original table count and row numbers.
   Charge auxiliary proof walks to the traversal budgets, with no depth cutoff. Do not retain local bindings from a cut proof.
   Bound rendering before copying source text. Preserve dispatch and runner counts even when the detail buffer fills.
   Distinguish a procedure relocation from a proven call target and an initializer declaration from startup order.
   For a positive scalar result, accept only checked operations in the proven subset. An expectation boundary proves only its value expressions.
   Continue to report all known dependencies below that boundary. Neither a positive scalar result nor an empty graph establishes image reuse.
3. Isolate runner-owned reporting only after a separate audit proves its observable output and status are replayable.
   Today's generated wrappers and `std:testing` calls are not automatically trusted. If all real images remain ineligible, report that result.
4. Sort reasons by execution stage and stable location. Keep a primary reason plus counts. Copy them into the ordered job result.
   Use the existing dispatcher rather than printing from workers. Keep `read_program_output` responsible for success, trap and timeout handling.
   The report must not change job ordering, exit code, output parsing or which executables run.

**Concrete accounting.** Two files in debug and release can produce four images. One failed debug case cannot erase its release result.
Print the mode with each image. Count executed test invocations using actual runner reports, never by multiplying declarations.
If a process dies before the summary, mark that image incomplete. Never invent passing tests from a previous run.

**Gate for reusing a verdict.** Time eligibility, image hashing and execution separately. If no eligible group saves time, stop.
Before reusing a verdict, require a deterministic runner, an exact identity for the image and all observations, complete output semantics,
and a forced replay comparison. Include target features, runtime policy and ordered tests. Filesystem failures and interrupted runs forbid publication.
An image hit cannot bypass `code_test_file_status`, negative diagnostics or IR assertions. No persistent verdict format is approved.

## 6. Arena diagnostics: ordering, not addresses

`src/checker/resource_contracts.fm` already tracks local owners and temporary origins. `resource_origin` can select one origin from a ternary.
That is not a proof of one arena region. Do not overload `Resource_Local.temporary` or let an arena warning change ownership acceptance.

**Recognition.** Initially recognize only checked declarations from the actual `std:memory` module in `library/memory/memory.fm`.
Use module and declaration identity plus verified argument and result positions. Resolve aliases; ignore unrelated procedures with the same name.
Recognize fixed and growing arena operations. Treat the checked `std:os.read_entire_file` declaration as an allocator-backed source.
Its success result can be empty, so a plain return of that view does not prove a stale storage escape.
An empty path fails before it touches the allocator. Carry a proven empty path through local copies, including those before the first arena operation.
Bind positional and named arguments to the file reader's path and allocator slots.
Keep existing region facts after a certain failure. If its handler exits, stop following that path.
For other direct calls, bind explicit arguments to checked parameter slots and inspect the callee body.
Seed only the arena pointers and allocators with known provenance. A callee cannot mutate the caller's analysis state.
Require a proven origin for the first successful result. Map it back to the caller's region at the call site.
Analyze a documented failure exit separately. Ignore work that runs only on failure when the caller exits on failure.
Accept an immediate status guard or an `or` handler that ends in a return. A call or reset in that handler does not affect the success path.
Apply literal boolean arguments and defaults to conditional failure logging.
Treat the checked `std:crypto/sha256.hash_bytes` declaration as a read of the input bytes unless the view is known empty.
Bound recursion and total work. Analyze no allocator callback or indirect call.
Use an opt-in diagnostic producer in `src/checker/quality.fm:quality_catalog` with a procedure declaration trigger.
Use the existing analyzer policy for severity and suppression. Do not add an unconditional extra pass through `check_contracts`.
The latter can skip resource work entirely for a program without unique or retained types.

**State per body.** A local arena has an identity and an ordered stack of regions. A mark records the arena, the saved boundary and a live token.
A tracked slice has an allocation site, region, last projection and state: live, ended with a site, or unknown.
A copied slice shares a region, not a local variable slot. An assignment changes the destination only.
Use a scratch arena per checked body. Do not attach lifetime state to all compiler symbols.

| Event | Transfer |
|---|---|
| Make a fresh arena | Create the root region. Reassigning an arena with outstanding aliases loses proof. |
| Mark | Retain the prefix, create a token at the boundary, start a new suffix. |
| Allocate bytes | Associate the returned slice with the current suffix on proven success. Track the boolean separately. |
| Copy or subslice | Copy origin and region. A new allocation into the same local never changes the old aliases. |
| Reset to a known mark | End the suffix and its descendants. Retire inner tokens. Reopen a fresh suffix at the same live mark. |
| Clear | End all regions, retire every token and start a fresh root. |
| Unknown mark, alias mutation or unsupported flow | Lose the affected proof. Do not revive ended views or claim live storage. |
| Read or write an element of an ended view | Warn at that use, with the original allocation and the first ending operation. |

Treat `assert(ok)` as success on the continuation only if it resolves to the builtin assertion with a terminating failure path.
The assertion can reject a direct helper's failure before its failure effects enter the continuation.
Also recognize `if !ok do return ...`. Once a guard proves success, skip later tests of the same failure status.
Reassignment or an unchecked acquisition loses that correlation.
Reading a slice length uses its header. If the header itself is behind an ended pointer, warn at the length read.
Fixed array and SIMD lengths do not evaluate their operands. Treat a copied header overwritten with a new slice independently of its old origin.
Use region records shared by all derived views. Reset touches popped regions, not every local. An outer reset must not overwrite an earlier ending site.

For the first warning, follow straight-line code with a recognized rejecting guard. Drop facts at unsupported joins and loops.
Process unconditional deferred releases in reverse registration order after return values are evaluated.
If a returned view then ends, cite the return. Include nonempty constant subslices and explicitly initialized record fields.
On the continuation after a checked subslice, two known bounds give its exact length even if the source length is unknown.
Report a shared origin once when several fields in a returned record carry the same stale view.
Do not assume conditional cleanup fires. Do not claim that absence of a warning proves a borrow safe.
A parser with a valid prefix, a reset suffix, an inner mark, a repeated reset and a fresh allocation at the old address exercises all five transitions.

## 7. Error summaries: exit contributions

**Scope.** `src/checker/semantic_or.fm:semantic_is_or_status` accepts more than enums through `failure_type_allowed` in `src/checker/types.fm`.
For this query require an enum last result and preserve its nominal identity. Do not reuse the wider predicate as a classification rule.
A zero-valued member denotes success, regardless of spelling. Keep success and missing evidence separate.
For an enum without a representable named success, report unsupported rather than inventing `.None`.
Do not infer an error API from a bare enum used as data. Run only on an explicit `errors` query.

**Representation.** Compare enum values in their backing integer type. Truncation can turn a declaration into a zero or nonzero alias.
Index the declared variants in declaration order. Preserve aliases for display.
Do not index by the raw discriminant. Use a word for small enums and a scratch bit set or top for larger sets.
A summary contains `may_succeed`, possible nonzero variants, reasons for widening and a source exit for each reported contribution.
An integer conversion can produce an enum value that has no name. Track possible unnamed failures separately from the declared variants.
Top means any variant plus possible success, not proven failure. A non-returning cycle cannot justify assuming success.
Keep the contributions found in checked code separate from that bound. They are path-insensitive candidates, not witnesses.
Export the same summary to `diff --errors module.name`. Copy the names out of each program before releasing that program.
Show the two summaries side by side. Include either summary's coverage gaps in the overall diff coverage.
Do not infer errors from every enum API in a diff.

| Exit form | Contribution |
|---|---|
| Literal last result | One enum value, or success for zero |
| End of a checked procedure | Include the implicit zero result if control can reach the end. A switch without a default can miss unnamed enum values. |
| Direct return forwarding the same last-result type | Include the callee summary, including possible success |
| `or_return` with unchanged enum | Add failures at the implicit return. Omit the continuation when a bounded check proves the status nonzero. |
| Read of a local with one checked initializer and no reachable write or alias | Follow the initializer. On the nonzero branch of an enum test, forward only its failures. |
| Conditional expression | Join contributions from its two value branches. |
| `or_else`, `or_break`, `or_continue` | Do not propagate the caught failure automatically. Analyze reachable enclosing exits. |
| `or err { ... }` | Forward only failures if the handler returns the bound status. A mapping contributes its replacement. |
| Bare named return | Read the named result before exit cleanup runs. If a prior write can change the value, widen. |
| Different enum, dynamic status, unchecked body or unsupported conversion | Widen in the caller's result domain. Never merge by member name. |

Recognize explicit guards so existing code does not need to use `or_return` to get an error summary.
Use checked binding identity and nominal enum identity. Scope a comparison to its branch and to the statements after a terminating branch.
Carry excluded values along the forwarding edge. A join keeps a value excluded only if every incoming edge excludes it.
Reject local provenance if a write, address escape or generated code can change the binding.
An ignored cleanup call does not propagate the cleanup's errors. A return captures its results before exit cleanup runs.
An assignment deferred directly in the procedure body cannot change that captured named result.
A cleanup in a scope that ends earlier can change the named status read by a later bare return.
Recognize a bare return immediately after a block with one unconditional literal assignment in cleanup.
Other nested cleanup and alias writes can require widening.
The summary reports captured statuses even if cleanup never finishes. For example, `defer intrinsics.trap()` prevents the caller from receiving a captured status.
A handler or mapping can contribute a replacement without propagating its input enum.

Store forwarding edges separately from ordinary calls.
Use a work queue. Revisit a procedure only when a new edge allows more results in the same mode.
Track exclusions for the first 64 declared variants. Beyond that limit, retain the result as possible.
Match a local break to its enclosing loop or switch. Use the checker's non-returning call rules for statement calls.
Use the same fallthrough analysis to find the implicit exit and stop scanning unreachable sibling statements.
Use the status's backing integer type to recognize constants.
Apply the proof to `or_return` as a standalone statement, a sole initializer or a sole expression in a discard assignment.
For a direct call, use a query-local proof that no normal exit returns zero. This proof does not imply that the call terminates.
Reuse the exit walk, checked status constants and same-enum forwarding. Inspect every possible explicit or implicit exit, including transfers during result evaluation.
Analyze the callee independently of its arguments. Keep transfers during argument evaluation, even when the call cannot return zero.
An unresolved target, unsupported status value or implicit exit prevents the proof. Do not follow locals or bare named results in this proof.
Treat a pending recursive dependency as unknown. Do not infer success from the absence of a proof.
Cache the result by checked procedure for the duration of one query. Do not reuse the cache across targets, source roots or queries.
Allow at most 12 active procedure proofs and 65,536 work units per query. Charge visits, list iterations, default matching and enum lookups.
If the proof cannot continue within these limits, retain the continuation in the error summary. The proof does not reduce coverage by itself.
Disable the procedure proof if a compile-time assertion is unverified.
Widen when an unsupported transfer can affect the implicit exit. The walk does not evaluate arbitrary branch conditions.
Inspect up to 16 levels of guard expressions and 64 levels of flow and value expressions.
Trace at most 16,384 return values per procedure visit. Retain the contributions collected before that limit.
Use the checked control-flow meaning of cleanup in `src/ir/lower_stmt.fm:lower_sync_named_returns_before_defer` as a reference.
Do not lower machine code to answer the query. If the checker cannot establish the last write, report the full bound and the retained contributions.

**Case that distinguishes the designs.** Map `.Denied` to `.Invalid` in one handler, then propagate a second call with `or_return`.
The result contains both variants. Replace the second call with success and only `.Invalid` remains.
Add a deferred assignment to the named status. The result changes only when the assignment runs before the return captures the status.
An explicit public ceiling, if adopted, must check all possible failures, reject `.None` in the list and survive a change in private implementation.

## 8. Diff and impact: identity across programs

**Input.** `diff old/root new/root` compares explicit source roots. `impact root module.name` uses one.
Register both as inspection commands. Default to the restricted execution policy and read pinned dependencies from each supplied root.
Report target, feature, collection and input differences before attributing changes to source.
Refuse incomparable targets for layout comparison. Do not invoke Git, materialize a checkout, fetch dependencies or execute generators.

**Snapshot.** Check one root at a time. Export compact rows into caller-owned storage before destroying the program.
Use `semantic_declaration` and `semantic_symbol` from `src/checker/semantic_facts.fm` and `semantic_view.fm` on the checked syntax.
`workspace_snapshot` in `src/checker/workspace_snapshot.fm` is useful for public type data, not a complete list of references.
Collect reference targets from actual uses, as `rename_collect_file` does in `src/checker/rename.fm`.
Do not retain a full second compiler arena, sparse worker IDs or the original AST for a later join.

Each row holds a logical collection and module path, declaration kind and name, overload discriminator, local span, public visibility,
signature, layout, contracts, relevant constant value, body fingerprint, outgoing reference roles and coverage.
Normalize root prefixes only. Keep module-relative paths for evidence. A single unambiguous declaration can change signature without becoming a rename.
For overloads, match exact signatures first. Match remaining pairs only when identity is unambiguous; otherwise report additions and removals.
The source file is part of a file-private declaration's identity.

**Equality rules.**

- Compare parameter order, types, calling convention, result layout, defaults and declared contracts independently of body text.
  Use nominal type keys for recursive references, not recursive expansion. Compare field order, offsets, size, alignment and enum values for layout.
- Fingerprint non-contract attribute entries in source order. Ignore list separators and contract entries so adding a contract leaves the attribute fingerprint unchanged.
  Compare that fingerprint and the checked contracts independently. A declaration can report both changes.
- Fingerprint ordered tokens excluding trivia for body edits. Compare referenced declaration keys separately.
  Use tagged, length-delimited data with existing BLAKE3 support. Confirm candidate identity against actual keys.
  Identical bytes are not proof of semantic equivalence. `#line`, `#file`, caller locations, generated inputs and configuration can make a move observable.
- Retain reference roles for call, type, constant, global initializer, provider selection and generic instance.
  A changed initializer can affect a root with no direct call. A skipped generator or unresolved dispatch contributes a gap.
  Unknown coverage on either side cannot become a claim of no change.

**Impact paths.** Traverse reverse references from each changed declaration in its own snapshot.
Use the old graph for removals and the new graph for additions. For changed bindings, report the old and new targets.
Keep one shortest stable path per affected declaration. Store and print each predecessor once, even in a long chain.
Collapse cycles by a visited set, and distinguish direct references from transitive references.
Reuse checked effect calls for runtime calls in omitted defaults and copied expansion bodies.
Keep the checked expression and the first omission site separately, including for recursive defaults.
Attribute omitted defaults to the omission site. Attribute each nested expansion and its calls to the caller's outer expansion site.
Do not treat a token in a copied body as a token in the procedure that defined it.
An explicit argument does not depend on the unused default expression.
Compare the set of checked references at each site. A newly resolved reference does not change the site's other bindings.
Pair a removed target with an added target only when one of each remains at that site and role.
For an ambiguous set, report each removal and addition separately.
Retain references used to compute bit-field widths regardless of whether a field value is supplied.
Link a procedure alias only where the checked target and visible alias agree. Preserve the resolved call independently of the alias spelling.
Give relocated declarations a location change, not a new identity, unless location-dependent semantics differ.
A suggested rename never suppresses a removal. Sort rows by logical module, name, kind and span.
Report a failed root independently. A failed parse is not a tree of deletions.

**Effects.** Compute positive evidence once per snapshot over the checked runtime call graph.
Keep declared flags independent of propagated effects. An active-state supplier stops that requirement at its own boundary.
An unresolved call, unavailable body or skipped generation does not establish absence.
Report a newly found proof after an unknown result as new evidence. Apply the same rule in reverse when a proof disappears.
Print the first step and the declaration at the end of one shortest proof. Do not copy every path into every declaration.
Report a proven call through local storage as a resolved call. An unproven reassignment leaves a coverage gap.
Propagate effects to aliases even when the target has no declaration row.
The JSON report includes declaration changes, binding changes and input changes alongside effects and reverse references.
Include public visibility in declaration summaries. Include the relevant fingerprint on both sides of a declaration change.

**Acceptance.** Compare a root against itself under different worker counts and checkout prefixes.
Then change only a default argument, reorder two fields, delete a selected overload, move a `#file` use and edit a skipped `#load` input.
Require different categories, a path for the old caller and an explicit gap for missing execution.
Time export, matching and traversal separately from ordinary compilation.

## Delivery decisions

Land one observable result at a time. Keep changes to [intent](../README.md), tests and user-visible fragments together.
A syntax change also needs formatter, source navigation, CLI help where applicable, diagnostics, documentation and bootstrap coverage.
Do not add a silent alternate language or accept a contract that the active target cannot enforce.

1. Establish the baseline with [the speed gate](speed_budget.md) and the existing fixtures. Count eligible bounds sites first.
2. Try section 3 without new syntax. Independently ship sections 1 and 2 as positive evidence only if the editor remains responsive.
3. Reuse the query transport for section 7. Evaluate sections 5, 6 and 8 separately. None depends on a service implementation.
4. Prototype section 4 in a test root after per-instance reachability and non-escape checks have an oracle.
   Keep the interface decision separate from the choice of static or context-based lowering.
5. For each candidate, compare identical inputs, debug and release behavior, one and sixteen workers, cold and warm cache results and fixed points.
   Run the relevant focused tests, documentation checks when affected, and the full project suite before integration.

**Still open for owner review:** whether to ship `requires`, negative filesystem contracts and public error ceilings;
whether the native-only service experiment merits a full language feature; whether any test image warrants persistent storage.
No current design authorizes optimizing from a partial editor graph, a warning, an inferred error list or a diff.
