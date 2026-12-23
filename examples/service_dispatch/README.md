# Scoped erased clock prototype

The carrier holds two words: a state address and a contextless procedure pointer. The dispatcher reads them and makes one indirect call. No proof data reaches the executable.

Mark each private two-field record with `@(scoped_service_carrier)`. Define its private dispatcher in the same module. To bind a temporary, construct it in the `#provide` initializer:

```formula
#provide {
	Clock = &Erased_Clock {rawptr(&manual), #bake_arguments(erase_tick, State = Manual_Source)},
} {
	return read_clock(offset, step)
}
```

To reuse the pairing code, define a private factory in the same module:

```formula
@(private)
manual_carrier :: proc "contextless" (source: ^Manual_Source) -> Erased_Clock {
	return Erased_Clock {rawptr(source), #bake_arguments(erase_tick, State = Manual_Source)}
}
```

Declare the state in the caller. Initialize a local carrier with `clock := manual_carrier(&manual)`.
Use `&clock` only in a `#provide` initializer. Several bindings can use the same local carrier.
Both branches of a conditional initializer must supply a valid pair. See `read_selected` and `read_nested`.

The private dispatcher forwards the paired address and the operation parameters to the paired thunk. The thunk restores the original pointer type and calls a known contextless procedure. The checker reports E6456 if it cannot verify that the typed target keeps the borrow within the call.

Put each operation parameter after the receiver in the dispatcher, after `rawptr` in the callback and thunk, and after the typed receiver in the target. Use the same parameter types and order at every step. Forward each parameter by name as a positional argument, with no expression or conversion. The forwarding signatures take no default or variadic parameters.

Return the call directly from the dispatcher and thunk. If the operation returns several values, keep their exact types and order. A value in any result position must not borrow the provider state.

The example selects a fixed or manual clock at runtime. Both targets add the requested offset and two steps to the clock reading. Run with no argument for 21, or with `manual` for 31.

Pass the address of an ordinary local variable directly to the factory. The factory must return the pair using its single pointer parameter.
The caller cannot copy, modify or return the carrier. An ordinary string note with the same spelling does not enable the contract.

The portable database test freezes and rebuilds this example with no text source present. To test rejection of a stale database, build the compiler on revision `a09b74a5` with only the parser attribute changes. Pass its absolute path as `FORMULA_SCOPED_DB_PRODUCER` when running `formula test tests/scoped_dispatch_database.fm`. The test freezes an escaping carrier with that producer and verifies that the new compiler refuses to build it.

The compiler registers carrier types with their declarations. If none are registered, it skips the carrier checks. Otherwise, it indexes the types and dispatchers before scanning checked source nodes and verifying each pair. The existing lifetime work list checks each concrete target and borrowed parameter once.
