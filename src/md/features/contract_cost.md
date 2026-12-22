# Cost of checking contracts

The full [effect graph](effect_contracts.md) visits every checked body before propagation.
On the structured compiler workspace, sampling puts most of this cost in the body walk.
Only discovery is independent. Reverse links, propagation and diagnostic evidence depend on call order.

Give workers contiguous batches of callers. Keep the pending nodes and default argument set local to each worker.
Publish calls in caller order after all workers finish. A worker can follow direct declarations and expansions.
If resolution needs a value, discard that caller's partial list and repeat the body on the main checker.
Projection can evaluate a constant index. Workers must not share the evaluator or its caches.
This also keeps local binding proofs and callback guards on the ordinary path.

Use the serial walk for small programs, closed frontiers and filesystem policy.
Keep implicit filesystem checks even on leaves. For other walks, a child with no syntax edges
cannot contain a call. Skip it before pushing it onto the pending stack.

The effect walk and default discovery specialize on their pending entry type.
Only service discovery carries lexical provider state. Ordinary walks and replacement checks keep a 16-byte entry.
