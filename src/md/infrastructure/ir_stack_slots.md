# Shared stack slots in the IR

Status: **Implemented on 2026-12-09, for debug and release.**

## Purpose

Two locals of 64 bytes or more that are never live at the same time take one place in the frame. A procedure that fills six 64 KiB buffers one after the other then has a frame of 64 KiB, not 384 KiB. This matters for deep recursion, for the small stacks of fibers, and for the stack probes of large frames.

The AST backend, deleted in step 4 of [one_ir.md](one_ir.md), did this with `color_proc_stack_slots`, which read the AST. The IR path gave each slot its own place, in both modes; `tests/dce_stack_rodata.fm` found it when debug started to go through the IR.

## Design

Two parts, each where its information is:

- **The lowering marks the end of each scope.** At the end of a block that falls through, after its defers, `lower_stmt` emits one `Slot_End` for each local of 64 bytes or more that the block declared and that lives in a `Slot` of its own. Only the lowering knows the scopes, and the rule of the language: a pointer to a local is valid until the end of the scope of the local.
- **The register allocator places the slots** (`stack_slots_place`, `src/backend/stack_slots.fm`), after the passes, on the positions of its own linear order. When a procedure has two slots or more of 64 bytes or more, it computes an interval for each of them, then gives two of them one place when their intervals do not meet; each other slot gets a place of its own, and a slot that no instruction reads or writes gets none. With fewer than two, nothing can share: each slot takes a place of its own and the allocator analyses nothing, which is the case of most procedures.

### The interval of a slot

The allocator first follows each address that comes from a slot through `Add` and `Subtract` of an offset. An address that goes anywhere else than the address operand of a `Load`, `Store`, `Vector_Load`, `Vector_Store`, `Zero`, `Copy`, `Move_Memory` or `Fill_Zero`, or the result buffer of a `Call`, makes the slot **escape**: a call, a store of the address, a `Phi`, a `Select`, a comparison, a return.

- **A slot that does not escape** has each of its reads and writes in the IR. A backward liveness over the blocks gives where its bytes are live. A `Zero` or a `Copy` of the whole slot, the result of a call into the whole slot, and a `Slot_End` end the liveness (above them, the bytes are dead); any other access needs them. The liveness carries the bytes around a loop that reads them before it writes them.
- **A call writes its result type, not its buffer.** The lowering gives a call the base of a larger slot as its buffer: a variant into a union (`u: Choice = make_big()`), the first field of a literal (`Pair{first = make_big()}`). Such a call writes a part of the slot, so the bytes after its result stay live above it. The selector gives the size of the result of each call (`Register_Convention.call_result_bytes`, from the type of the callee). Until 2026-12-09 a call into the base of a slot ended the liveness of the whole slot; no test showed it, as in each such form today a `Zero` of the whole slot comes first or the other bytes are never read, but a lowering that writes `x.first = make_big()` straight into `x` would have let another slot take the bytes of `x.second`.
- **A call that also takes the slot as an argument** reads the slot through that argument, so the slot escapes. No source gives that form today: an assignment writes the result of a call into a temporary first, and a named result is a slot of its own. So no run test reaches the rule ([tests_as_code.md](tests_as_code.md), "Rules that wait for patterns").
- **A slot that escapes** can be read through its address anywhere in its scope. A forward reachability from each access to the next `Slot_End` gives where it can be read: an exit from the scope by `return`, `break` or `continue` carries no `Slot_End`, so the slot stays live on that path to the end of the procedure, or around the loop. Without a `Slot_End` (a local of the body of the procedure), the slot lives from its first access to the end.

The interval is the least and the greatest position of the live parts, as for the interval of a value. Each block where the slot is live at entry adds its start, each block where it is live at exit adds its end, and each access adds its position (a `Slot_End` adds its position only for a slot that escapes).

## Subtleties

- **A local with no zeroing** (`buf: [N]u8 = ---`) has no access that ends its liveness: its slot is live from the entry of the procedure to its last use. That is correct and gives less sharing.
- **The passes keep `Slot_End`.** It has an effect (`IR_OP_HAS_EFFECT`), so no pass removes or moves it. SROA, the alias analysis, the vectoriser and SLP skip it when they count the uses of a slot, so a marker never makes a slot escape. The inliner copies it with the slots of the callee. The selection emits no code for it.
- **The two kinds of slot need two analyses.** The liveness of a slot that escapes cannot come from its accesses, as the reads through its address are not in the IR. The scope of a slot that does not escape is too long: six buffers in one block, each read only before the next is declared, share one place only by their liveness (`six_same_block_direct` in `tests/dce_stack_rodata/lib.fm`).
- **The minimum is 64 bytes** (`SLOT_SHARE_MIN_BYTES`), as in the AST backend before it: smaller slots cost little frame, and SROA often moves them into values.
- **The order is the order of the values**, so the layout is the same for each thread count.
- **A slot of the startup is not in the frame** (`FLAG_SLOT_STATIC`, [one_ir.md](one_ir.md), "Step 2, conventions, the startup and `--no-simd`"). It takes its own place in a block of static data, shares it with no slot, and the analyses above skip it.

## Refused forms

- **Scope numbers carried on each slot, compared in the allocator.** A pass can move an access out of the region of its scope, and the inliner would have to renumber the scopes of the callee.
- **One slot for two locals, chosen by the lowering.** It shares only by scope, not by liveness, and a pass then sees two locals with two layouts in one slot, which stops SROA.
- **Reading the AST in the allocator**, as `color_proc_stack_slots` does. The selection must not read the AST ([one_ir.md](one_ir.md)).
