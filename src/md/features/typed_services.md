# Typed services

A caller can supply a clock or a disk deep in a direct call chain.
Tests can replace one provider without changing the other callers.
A module parameter alone cannot select two states of one type in the same scope.

## Contracts and dispatch

An interface has a declaration identity in both source text and FMDB.
Its name does not introduce a runtime type. Keep an absent contract distinct from an empty contract.
Compute transitive requirements to a fixed point. Check each declared bound and expose that bound to callers.
Evaluate all initializers in the outer scope before installing a binding.
Resolve names in a default at its declaration and providers at the first omission.

Specialize direct calls only on provider types that the procedure needs.
Pass state pointers after ordinary parameters. Two instances of one type share code.
Use the same concrete target for reachability, effects, inspection and lowering.
An unbound template has no standalone IR. A source name selects all emitted variants.

## Ownership

A provider borrows local state. Follow aliases through synchronous calls and reject escapes.
A private scoped carrier must pair a known callback with its matching state.
Recheck the carrier when loading FMDB. A valid digest identifies the saved syntax without proving its lifetimes.
Test this rule with unchecked syntax in the current format. An older format can fail before the checker sees the carrier.
Task submission can transfer a local once. Cancellation cannot restore ownership because a worker can already have observed the state.
