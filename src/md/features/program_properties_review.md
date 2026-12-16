# Challenges to the eight proposals

These are design counterexamples, not results from an implementation. Numbers refer to the [proposals](program_properties.md).
The first review attacks the initial design. The second attacks its replacement.

## First review: where the original guarantee fails

1. **Effects.** A procedure calls a function pointer under `push_context`. A graph of direct calls misses the target.
   The context graph can omit even direct calls there. An empty set then certifies an actual file read.
   Separate unknown calls from known effects. Do not select the first witness by worker completion order.
2. **Queries.** LPF skips a generator that creates the only blocking call. A hover based on the partial graph says the opposite of a build.
   An editor can also retain an ID after the workspace reuses its storage. Version the result and expose missing evidence.
3. **Contracts.** A callback bypasses checks emitted only at direct call sites. In `offset + 16 <= len(data)`, addition can wrap.
   A proof about a mutable slice descriptor can also survive its replacement. Enforce at entry and tie facts to values.
4. **Services.** Two hidden provider scopes call the same generic through a stored procedure pointer.
   Which scope wins when the pointer escapes? Specializing every combination also multiplies machine code.
   Try an explicit typed argument and ordinary specialization before adding a binding construct.
5. **Test reuse.** Two tests share a counter. Skipping the first changes the second even with identical code and no host calls.
   A test can also observe addresses or scheduler order. A set of named services cannot certify determinism.
   Change the unit of reuse and demand positive evidence of isolation.
6. **Arenas.** `arena_reset(&arena, mark)` preserves earlier allocations. Invalidating every view rejects correct parsers.
   Reusing the same address after reset does not revive an old slice. Model nested marks and allocation history.
7. **Errors.** A handler catches one failing call and a second call returns the same variant.
   Subtracting the variant from a procedure-wide set hides it. Compute what escapes at each exit before taking the union.
8. **Diff.** Two identical wrappers change names in one revision. A hash cannot decide their lineage.
   An unchanged call can bind to a different overload. Compare checked bindings and distinguish evidence from guesses.

## Second review: what still breaks after the rewrite

1. **Effects — hold the new restriction.** A bounds failure calls the current handler. The handler logs to disk.
   No source call in the frame names that handler. A strict claim about all execution must include implicit runtime edges.
   Test the default and replaced handlers, deferred calls and foreign entry. Report an unresolved hook as unknown.
   A source-only explanation can ship first if it labels its scope. It cannot certify absence.
2. **Queries — try positive evidence.** Change an imported helper without touching the open buffer.
   A document revision alone admits the stale path. Bind replies to the whole workspace generation, including overlays.
   Cancel a pending query during a workspace rebuild. Its reply must never point into the next snapshot.
3. **Lengths — try existing guards first.** A helper writes a byte to an output stream before its first index.
   Adding an entry guard changes observable behavior on short input. Never infer a new precondition from the first access.
   Compare traces on short input. If existing guards suffice, reject new syntax for this use case.
4. **Services — challenge the local example.** Binding a reader to one procedure does not exercise transitive replacement.
   Test `run_application → save_draft → save_note` with both host services replaced. See [scoped substitution](program_properties.md#4-scoped-service-substitution).
   A saved callback can outlive the borrowed clock. Reject its escape. Test nested bindings, early return and deferred cleanup.
   Compare two states of one provider and an unrelated binding. Neither must duplicate a clock-only body.
   Keep the scripted deadline test for read order. It cannot decide whether to adopt `provide`.
5. **Test reuse — no hits yet.** The same arithmetic test can observe a different rounding mode or target instruction set.
   Start with integer-only operations and a controlled runner. Include the harness, not only the test body, in the proof.
   If a closed image is cheaper to run than to certify, abandon this cache. Never use an impact report as a substitute.
6. **Arenas — limit the diagnostic.** An arena has two pointers. The second resets to an earlier mark after the first stores a view.
   A mutable alias also invalidates the apparent ordering of marks. Forget unsupported state, including stale inner marks.
   Require a separate proof for growing arenas. A missed warning cannot justify treating a load as valid.
7. **Errors — keep the result advisory.** A deferred action writes a named result after the return expression.
   Widen an exposed or cleanup-modified result. Unresolved returns must still include success as a possibility.
   Absence of listed errors never proves termination or justifies removing the call itself.
8. **Diff — require coverage labels.** An unchanged generator reads a different `#load` input.
   The restricted checker can see identical source on both sides. Show unknown generated behavior, not an empty change set.
   Distinguish an unavailable root from a deleted one. Do not silently run either revision to fill missing information.

## Follow-up review of transitive service binding

The local clock experiment checked read order only. It gave no evidence for or against substitution through an unchanged caller.
These cases challenge the revised `provide` design. They are acceptance criteria, not passing compiler tests.

| Counterexample | Required outcome |
|---|---|
| An alias imports `clock`; another module also exports `now` | Substitute only the resolved marked operation of `clock`. |
| A pointer to `run_application` exists before the binding | Resolve it under the current selection or reject the call. Never call the host by accident. |
| Two tests use `fixed` with distinct local states | Share code, keep separate read counts. Swapping test order must not change either count. |
| A clock logs through the selected filesystem | Include the filesystem in this instance key. Without logging, share the clock-only instance. |
| A file provider timestamps writes through that logging clock | Reject the provider cycle with both operation names. Ordinary recursive helpers remain valid. |
| A helper shadows a clock, registers cleanup and returns early | The inner cleanup observes the inner clock. The outer cleanup observes the outer clock. |
| One root contains both a bound test and an unbound production entry | Keep the host reachable from production only. Check both call paths, not just the executable's symbol list. |
| A provider stores its state pointer in a global through a helper | Reject the escape or missing proof. A successful direct-call rewrite cannot establish lifetime safety. |

**Remaining risk.** The existing local resource checks do not prove arbitrary pointer non-escape.
Start with providers that access scalar fields directly. A forwarded state address needs a checked non-escape summary.
If that proof costs more than the call substitution saves, measure the explicit-provider baseline before extending the accepted subset.
The performance comparison must use identical read order, failure behavior and mutable state.

## Two ways to fool the performance experiment

- **Move work instead of removing it.** Collecting edges eagerly can slow every worker while a serial phase looks faster.
  Compare full builds with and without observers. Exercise retries and replaced bodies. Compare peak memory as well as elapsed time.
- **Change the program being timed.** A more restrictive input contract can remove observable error handling.
  Compare equivalent behavior first. Reject an apparent speedup that changes failure order or drops a cleanup.

## Integration review

The [implementation design](../infrastructure/program_properties.md) addresses these failures across features:

| Interaction | Failure to reproduce | Required result |
|---|---|---|
| Workspace and contracts | Replace a previously checked body with a blocking call during a modification wave | Same diagnostic as checking the final source directly, with no stale path |
| Query and lowering | Request a blocking path without an active contract | Evidence must not enable an entry trap or change the executable |
| Length and SSA | Four indexes reload one descriptor into four different IDs | Use the forwarded value in phase C. Never merge by spelling |
| Service and cache | Swap two implementations with identical signatures on a warm build | The selected target and observable state must change together |
| Test and runner | First checked program is destroyed before harness compilation | No dangling symbol or eligibility decision from the first check |
| Arena and ownership | A valid owner survives a mark reset | Only the invalid suffix view receives the diagnostic |
| Errors and cleanup | A deferred write changes the last result | No narrow promise or branch removal based on the earlier return |
| Diff and editor | A generated declaration is absent only under restricted execution | Report the policy gap, not a deletion or a complete negative result |

## Decisions for the owner

- **First experiment:** extend the existing guard proof in phase C. Compare earlier elimination only if the compiler still spends time on redundant checks.
- **First user-facing result:** explain a known blocking path on demand. Decide whether strict filesystem contracts must cover failure handlers before promising absence.
- **Next evidence:** test transitive `provide`, a local arena diagnostic, error summaries and a two-root diff independently.
  Require a concrete workload before combining their data structures. Keep persistent test reuse on hold.
