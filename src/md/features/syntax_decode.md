# Dense syntax decoding

The shape determines the order of the deltas before the reader touches their bytes.
Use that information to reduce work per node. Keep the dictionary and the wire format unchanged.

Pass each predictor directly to the scalar reader. All four operands use the slot.
Fixed mask tests remove the dynamic operand index and the field switch. When the token
is the last field, the reader can skip all remaining tests.

Reading both span deltas together cost more instructions on the compiler snapshot.
The pair needs a length check, a continuation check and a separate path for long deltas.
One scalar path reports the first invalid field in wire order, even when a later field is truncated.
It rejects zero and overflow after adding each delta to its predictor. Graph and span checks stay shared.
