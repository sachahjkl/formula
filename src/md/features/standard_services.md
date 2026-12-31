# Standard services and replay

The compiler seed builds the low-level library before it can parse a service declaration.
Keep the interfaces in `std:services` above those modules. A self-hosted application selects
the providers at its entry point. The same procedure can then use host state or a recording.
See [service binding](typed_services.md) and [TLS and application cryptography](security_services.md).

## Ownership

Pass caller buffers across a service boundary. A reader or writer can retain a receiver pointer
after its binding ends. Keep the stream inside the provider and complete short transfers there.
File handles belong to one provider instance. Reject a closed handle and a handle from another instance.
An opaque handle can identify an open file without exposing a simulated disk pointer.
Reserve zero for exhaustion. Stop at the largest `uintptr` on the target.
Reusing an identity after wraparound can make a closed handle valid again.
Use the typed byte copy when cloning a borrowed slice. A raw pointer loses the proof that
the copy reads elements without retaining the source.

Each structured task can receive one local state through `std:threads.task_transfer`.
The marker preserves its address and adds no allocation. The task group covers the lifetime
of the caller's stack. The caller loses access even if submission fails. Use a loan when the
caller needs the state again after the join.

## Replay

The same session orders clock readings, file operations and allocation failures.
Replay consumes recorded inputs in order. A mismatch must stop the simulation before a
host operation can hide it. Keep civil time separate from monotonic deadlines.
The [history example](../../../examples/service_history/main.fm) verifies a database pin
before reporting the generation count. Capture normal output and errors separately.

A controlled fiber run borrows the choice callback and uses logical time.
The callback must see only ready fibers. It cannot retain a queue entry across dispatches.
Advance time to the next deadline only after the ready queue empties.
A real descriptor wait in this mode introduces an input that the recording cannot reproduce.
Keep native descriptor readiness and cancellation on the host reactor.

Use a reproducible stream for sample selection and program mutation. Keep the draw order
stable so a recorded seed still identifies its input. Require `Secure_Random` for keys and nonces.
An exhausted recording must fail without obtaining new bytes from the host.
