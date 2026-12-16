# Checked program properties

**Proposal for review.** These eight decisions are independent. Examples describe behavior, not new syntax.
The [two reviews](program_properties_review.md) record counterexamples and open questions.

Start with two independent experiments. Explain a known blocking path using existing contracts.
Then [test whether earlier proofs save work twice](#can-a-proof-pay-for-itself-twice) on existing source.
Neither requires new syntax, a persistent dependency graph or an ABI change.

## Shared limits

Distinguish a declared promise, a proven fact and missing evidence. A caller can rely on a promise only within its stated trust boundary.
A successful compilation does not certify external code. Missing evidence cannot justify removing a check, skipping a test or reporting no impact.

Share resolved identities, not a universal graph. Effects follow calls, impact also follows types and data, and lifetimes follow values through control flow.
Keep source locations relative to one checked snapshot. Do not retain compiler arenas for later queries.
Preserve existing behavior when no new contract or query requests information.

Use the [release self-build gate](../infrastructure/speed_budget.md) for each change and for the combined result.
Compare unchanged sources first. Measure an opted-in workload separately. Count graph edges, temporary bytes and generated instances where relevant.
Keep evidence paths, test fingerprints and comparisons off the normal build path. A new serial walk needs measured justification.

## 1. Inferred effects

**Decision: try one restriction, no closed list on every procedure.** A frame must never read a file, even through a nonblocking file API.
Blocking describes scheduling. File access describes the resource. One does not imply the other.

Start with a negative filesystem contract at an entry and trusted annotations at the host boundary.
Audit a small, closed group of primitives first. Treat foreign code, assembly, unclassified host intrinsics and unresolved callbacks as unknown.
For the new strict contract, reject both a forbidden effect and an unknown target. Distinguish the two diagnostics.
Preserve the [dynamic callback checks](dynamic_contracts.md) for today's contracts. They do not prove a new static restriction.

Reuse [effect propagation](effect_contracts.md) in `src/checker/effect_contracts.fm`. A context replacement cannot hide file access.
Follow resolved runtime calls, including expansions, default expressions evaluated at the caller, cleanup and selected generic bodies.
Keep compile-time execution separate. Include implicit calls such as the active bounds failure handler. Until coverage is complete, report source paths only.
Do not enable the strict contract on incomplete evidence.

Propagate new bits only. Recursion settles when no new bit arrives. Keep the existing source of active state as a boundary for that requirement alone.
Skip the new work when no observer needs it. Compare collecting edges during checking with the existing optional walk before changing either.

**Deciding case.** A frame calls a recursive helper under a replaced context. Only one branch reads a file.
Reject the frame and identify that branch. Replace the read with a path join and accept it. Replace it with an opaque callback and report missing evidence.

## 2. Property queries

**Decision: explain one existing effect first.** A developer needs the reason a call blocks, not a list of all inferred flags.
For a selected checked procedure, return the property, its status, the source of the fact and one ordered path of call sites.
For example: `frame → load_icon → read_file`, with the blocking declaration at the end.
Show a declaration as a promise, a reachable operation as evidence, and incomplete coverage as unknown.

Use the same query for a command and [LPF](lpf.md). Resolve the selected overload and instance before traversal.
For a positive result, search on demand in breadth-first order. Break ties by module, path and source offset, then stable instance identity.
Visit each instance once. A truncated display must say that more steps exist. Never infer absence from a search limit.

The editor worker owns the snapshot. Include workspace generation, imported overlays, document revision, root, target, configuration and execution policy in the request identity.
Copy only the answer before retiring the snapshot. Discard a late answer after an edit.
Honor [LPF execution policy](lpf_execution.md): never execute a generator to complete a hover.
A known path remains useful even if another branch is unresolved. A negative answer needs complete coverage.

**Deciding case.** Give two paths equal length and reverse worker order. Require identical paths with one and sixteen threads.
Hide the only callee behind skipped generation. Expect unknown. Compare editor and command only under matching policies.

## 3. Integer and slice contracts

**Decision: exploit existing guards first.** Only consider an explicit minimum length if a real cross-procedure case remains. A decoder needs 16 bytes.
The initial predicate is `len(data) >= 16`. It says nothing about alignment, initialization or the validity of a forged pointer.
Defer general refinement types, dependent products and arbitrary predicate calls.

Never infer an entry check from a later access. Earlier side effects must keep their order.
For an explicit contract, evaluate arguments once. Check the incoming descriptor at procedure entry, before user code, including indirect calls.
Use the normal failure path with the contract location. A failed precondition is a programming error.
A parser of external data must still return its ordinary truncation error before calling the decoder.
Limit the first version to ordinary Formula bodies. Do not change procedure type equality or foreign entry rules.

Use the same semantic check in debug, release and compile-time execution. Keep runtime checks unless the optimizer proves them redundant.
Do not make compilation success depend on optimization. A compile-time invocation that violates the condition fails during evaluation.
Attach the fact to the checked SSA value. A replacement descriptor needs a new proof.
Only use facts true on every incoming edge. Drop facts on uncertain mutation. Never infer non-wrapping addition from a wrapped comparison.

Feed the fact to the existing bounds pass in `src/ir/opt_loops.fm`. Do not clone a body to remove its entry check.
**Deciding case.** For a non-inlined decoder, keep one entry guard and remove repeated checks for indices 0 through 15 in release.
Exercise lengths 15 and 16 through direct and indirect calls. After replacing the slice, retain the check for index 15.

## 4. Static service substitution

**Decision: try ordinary parameters before adding language support.** A retry loop must stop exactly at its deadline.
Separate the decision from the clock read. If one timestamp suffices, pass the value.
For repeated reads, pass an explicit state pointer and a statically selected read procedure through existing polymorphism.
Use `std:trace` providers in `library/trace/replay.fm` when runtime choice or replay matters.

A production caller selects the host reader. A test selects a scripted reader over its own ticks.
Keep each read in order relative to cancellation and other observations. The reader consumes one tick per request. Treat exhaustion as a test failure. Do not read the host as a fallback.
Specialize by procedure and state type, never by state address or timestamp. Give the same reader two independent states.
Compute effects from the resolved reader. A wrapper around a host clock retains that dependency.

Avoid an implicit provider stack. It makes the meaning of an escaping callback depend on a scope that no longer exists.
If callbacks must escape, pass an explicit provider with a lifetime that covers the call. Keep runtime dispatch visible.

**Deciding case.** Script ticks just before, at and after the deadline. The last tick must remain unread.
Compare results against the runtime provider. Inspect reachability and machine code for the test root alone.
Measure specialization count, text size and build time. If an ordinary value solves the case, stop there.

## 5. Reuse of test results

**Decision: defer persistent hits. Start with an eligibility report.** A passing test is an observation about an execution.
A procedure cache hit proves neither isolation nor repeatability. Absence of named effects is insufficient.

Use one independently initialized test image as the candidate unit, including startup, ordered tests and teardown.
Never skip an individual test in shared state. Keep compilation, diagnostic expectations and IR assertions live.
Begin with a closed integer arithmetic fixture including its runner. Require known deterministic operations, fixed inputs and fresh private state.
Reject host observations, address-dependent results, shared mutable state, threads, unknown calls and uncontrolled initialization.
Until those conditions are enforceable, always execute. An opt-in annotation alone is not evidence.

For a later experiment, hash the full pre-execution image and relocation description, runner and compiler identities, target features,
mode, selected tests in order, and all declared and observed inputs. Use exact keys as in [module caching](modules.md).
A missing input, unstable image or incomplete dependency list is a miss. Never publish failed, interrupted or partial runs.
A hit can save execution only. Compare the cost of producing the key with the time saved before adding storage.

**Deciding case.** Two tests increment one counter. Never reuse the first in isolation.
Change a loaded fixture without touching source. Require a miss. Run the same suite with reuse disabled as the reference.
Keep compiler qualification and determinism checks independent of reuse.

## 6. Arena lifetimes

**Decision: begin with a local diagnostic, not a memory safety guarantee.** A parser keeps a header, marks its arena,
allocates scratch and resets to the mark. The header survives. A view of scratch does not.

Recognize resolved arena operations, not procedure names. Track direct local arenas, nested local marks and allocation sites in straight-line code.
Push a region at a mark. A reset to a known mark ends allocations since that mark, including nested regions.
New allocations after reset get fresh identities even when their addresses repeat. Invalidate deeper marks after resetting an outer mark. Destruction ends all regions.
Start with fixed arenas only.
Carry origins through direct copies and subslices. A use after a known end cites the allocation, reset and use.
Check returns against deferred destruction before the value leaves the procedure.

For the first diagnostic, stop tracking a proof across an unresolved alias, escaping storage, unknown reset, loop or ambiguous join.
Do not use missing evidence to optimize. Leave field-sensitive storage, allocator callbacks and cross-procedure summaries for separate decisions.
Keep [resource ownership](resource_contracts.md) distinct: an owner can remain live while some of its views are dead.

**Deciding case.** Keep one view before a mark and one after it. Reset, allocate at the same address and read all three.
Only the old scratch view fails. Repeat with an outer reset and a copied subslice. Measure tracking cost on parser bodies.

## 7. Error sets

**Decision: report escaping variants of one existing error enum before enforcing public promises.**
Use the checker's fallible last-result convention. Exclude its success value. Do not introduce exceptions, new result layouts or implicit conversions.
A boolean failure carries no enum variants. Different enum types never merge by spelling.

Compute a conservative upper bound for each exit. A literal contributes its variant. An unchanged `or_return` contributes the callee's failures.
A handler that returns a replacement contributes the replacement at that exit. A handler that continues contributes no return there.
Join exits by union. For a dynamic return, opaque callback or untracked mutation, use the whole eligible enum and mark the loss of precision.
Include deferred writes to named results. Treat success separately from the set of failures.
Do not infer a narrow set from a body that was never checked.

For recursive groups, propagate growing sets to a fixed point. Bound memory by widening to the full enum when needed.
Expose possible errors in queries. A future explicit public ceiling must include every possible failure.
Clients rely on that ceiling, not the current implementation's narrower set.

**Deciding case.** Map a read error to a configuration error at one call and propagate it unchanged at another.
Both must appear. Remove the second call and check that the original disappears. Repeat through recursion and an unknown callback.

## 8. Semantic diff and impact

**Decision: compare checked roots on demand.** Show a reviewer's evidence for an edit. Do not use the report to skip tests.
Take two supplied source trees with explicit roots and matching target, options, dependency policy and compiler.
Expose configuration differences before comparing. Use the editor's non-executing policy by default and state where generation is missing.

Match by collection, module, declaration name and unambiguous overload identity. A file move within one module can preserve identity.
Compare signature, type layout, declared contracts, body and resolved references separately.
Compare inferred properties only when both sides support the same analysis. A changed binding matters even with identical source text.
An equal body fingerprint suggests a move or rename. It cannot establish identity. Keep ambiguous candidates as additions and removals.

Walk reverse references in both snapshots. Include calls, constant reads, type uses and generic instances where known.
Separate missing inputs from deletions. A skipped generator can hide a changed `#load` input.
Show one path per affected root. Mark indirect calls, missing roots and skipped generation as gaps.
Sort results by stable source keys. Do not persist a graph for future invalidation.

**Deciding case.** Delete an overload so an unchanged caller selects another. Report the changed binding using both snapshots.
Move two identical wrappers at once and refuse a guessed pairing. Measure time and peak memory outside the build.

## Can a proof pay for itself twice?

**First experiment: remove work before it multiplies.** Try a decoder with an existing early return on short input.
Use the shape of `get_u32` in `library/bytes/endian.fm`, but use checked indexing in the experimental body.
Keep the current unchecked helper as a performance reference, not as the only baseline.
Try the same pattern in an actual compiler reader. Count eligible sites before adding a language feature.

`lower_bounds_check` in `src/ir/lower_expr.fm` emits one `.Bounds` instruction with a failure location.
`optimize_release` in `src/ir/opt_pipeline.fm` inlines before phase C calls `opt_bounds_eliminate`.
A late removal can improve machine code after the compiler has already copied and analyzed the check.
A fact at construction can avoid both costs. One check is not a whole control-flow block.

Compare three builds on identical checked source:

1. Keep the current pipeline.
2. Recognize a dominating minimum length but emit the same checks. Measure the cost of finding the fact.
3. Use that fact before emitting a constant index check. Measure how much downstream work disappears.

Start with an immutable descriptor, a constant nonnegative index and a single fallthrough after a rejecting guard.
Discard the fact outside that path. Never move a trap across a write, argument evaluation or cleanup.
Do not clear context requirements by counting deleted checks. Other checks and callbacks can still need the handler.
Count checks before inlining, copies, remaining checks, instructions selected and spills. Compare the hot loop and failure locations.
If phase C already removes every check, expect only a possible build gain. If no real sites qualify, stop.
If the smaller body now crosses an inlining threshold, check whether *more* copies erase the gain.

| Proposal | Work the compiler can avoid | Work the program can avoid | Reason to reject the optimization |
|---|---|---|---|
| 1. Effects | Record resolved calls once instead of rediscovering them in a second syntax walk | A separate proof of no memory writes can preserve a load across a call | More writes on the hot checking path; a callback can mutate memory without blocking |
| 2. Queries | Reconstruct paths only when asked | None expected | Retaining all snapshots costs more than a new query |
| 3. Lengths | Avoid creating checks and their inline copies | Drop comparisons still left after phase C | A duplicate entry check slows the common path |
| 4. Services | Pass a sampled value when only one read is needed | Eliminate indirect dispatch for a fixed reader | Instance growth or changed sampling semantics |
| 5. Tests | None for a full build; reuse can skip test execution | None in the delivered program | Hashing the image costs more than running it |
| 6. Arenas | Local diagnostics alone save no compiler work | No initial optimization | Two live views can overlap even when both lifetimes are valid |
| 7. Errors | Avoid constructing impossible branches only from a complete, stable proof | Remove an impossible failure branch without inlining | A widened set or a replaced body invalidates the proof |
| 8. Diff | No normal build work | None expected | Using an incomplete impact report for invalidation |

**Challenge the graph design.** Compare today's optional walk with emitting compact call records in worker-local storage during checking.
Publish records only for committed bodies. Discard retries, speculative `compiles` checks and superseded bodies.
Count the extra bytes written on programs with no observer. Compare diagnostics and resolved edges before removing any walk.
Keep separate transfer rules for context, effects and errors. A shared event is cheaper only if its consumers actually use it.

**Challenge purity.** `src/ir/opt_alias_loads.fm` already distinguishes pure calls.
A negative filesystem or allocation contract must never set `FLAG_CALL_PURE`.
A narrower experiment can ask whether a direct callee can write one particular location.
Require a proven memory summary covering aliases, nested calls and hidden state. Exclude atomic and volatile observations.
Preserving a load does not authorize deleting, duplicating or moving a trapping call. Compare a read-only helper with one write through an alias.

**Separate the measurements.** Compare compilers on one frozen source tree, then check each revision's own release fixed point.
Measure the generated reader in a separate run with identical input, observable output and both short and full records.
Use elapsed time and user instructions for both axes. Inspect code size and assembly, but never equate fewer instructions in a listing with faster execution.
The new compiler is itself a generated program. A faster self-build alone cannot tell which axis improved.
Report wins, losses and unresolved noise separately. A tool-only gain does not count toward the release gate.
