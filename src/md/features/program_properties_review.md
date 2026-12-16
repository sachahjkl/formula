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
4. **Services — prefer a value when equivalent.** A retry loop observes cancellation between reads.
   Hoisting all clock reads to the caller freezes time and changes termination. Check the order of reads and cancellation.
   A new language mechanism needs a real case that an explicit state and reader cannot express at acceptable cost.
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

## Two ways to fool the performance experiment

- **Move work instead of removing it.** Collecting edges eagerly can slow every worker while a serial phase looks faster.
  Compare full builds with and without observers. Exercise retries and replaced bodies. Compare peak memory as well as elapsed time.
- **Change the program being timed.** A more restrictive input contract can remove observable error handling.
  Compare equivalent behavior first. Reject an apparent speedup that changes failure order or drops a cleanup.

## Decisions for the owner

- **First experiment:** compare early elimination on existing guards with the current late pass. Require no new syntax.
- **First user-facing result:** explain a known blocking path on demand. Decide whether strict filesystem contracts must cover failure handlers before promising absence.
- **Next evidence:** test a scripted clock, a local arena diagnostic, error summaries and a two-root diff independently.
  Require a concrete workload before combining their data structures. Keep persistent test reuse on hold.
