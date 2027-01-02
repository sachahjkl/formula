# Closure transfers across calls

A procedure can pass a callback back to its owner. Only a value with an environment from the frame being left proves E5051.
The type of a result gives no such proof. A procedure can ignore its first argument, return the second, or replace both.

The checker already knows which procedure, branch, parameter and result each expression selects.
Record the transfers during that check. Reuse the operations that describe a deferred assignment and a loop iteration.
Reading a second copy of the syntax by name lost shadowed bindings, tuple positions, selected declarations and cleanup order.
The machine IR also arrives too late for a check that emits no code.

An expression insertion keeps the caller's frame. Read its typed result in the generated file through the recorded insertion binding.
Use the same result position, storage aliases and selected branches as for an ordinary operand.
For a write or an address, resolve the fragment's storage before applying the caller's field or index offset.
Otherwise a write through an inserted alias can disappear or replace the wrong field.
Restore the caller's file before recording the enclosing transfer or reporting an escape.
Running the generator again can repeat effects. Looking for capture names in the fragment also counts discarded arguments and unreachable branches.

An array declaration with several names reads one value before it writes any binding.
Project each name at its element offset. A blank advances the offset, and the type of the last binding gives the width of `..tail`.
Keep the projected loop sources with the captured fields. A later turn can return a field that the first turn only moved.

## What survives a check

The concrete procedure owns the recording. Only the coordinator can use another procedure's published recording.
A worker's local numbers and type numbers can still change. A discarded specialization must discard its recording with its body.
An invocation has private bindings. No replay can change the locals that the backend reads or execute a compile-time effect.

A probe borrows the caller's scope. It cannot append to the caller's journal.
The caller's statement sequence lives on its stack. Clear the copied sequence pointer before any probe setup can fail.
Otherwise a recycled probe retains the pointer after the caller leaves the block.
An address, a reference capture or a reference binding can expose a local during a probe.
Use the probe's declaration checkpoint to distinguish borrowed locals and private symbols.
Keep an undo journal for the flags of borrowed locals that change.
Restore those flags on every exit, including a wait. A nested probe restores the flags it found at entry.
Locals created by a private body keep their flags for that body's transfer analysis.
A concrete body checked inside that probe owns a separate journal, just as in an ordinary check.
When a probe creates and directly calls a procedure literal, check its body at the call.
A type query, a procedure value and a call to a named concrete procedure can use the signature alone.
Solve these private bodies before restoring declarations or diagnostics. A failed transfer makes `compiles` false.
The next specialization starts with its own inputs and answers.

An early request can reach an ordinary helper before its body pass.
Use the same replay for dependency discovery and escape checks. Stop at the first missing transfer.
The local table reserves its entire index range before checking any body. Number shared cells beyond that range.
Checking a new helper can then add locals without renumbering a live address in a request or a completed answer.
A probe borrows the body and restores its annotations. If the body waits, suspend the caller.
Once the helper is ready, retry only the request that needs it. Keep the queue, answers and subscriptions.
Never check an unused initializer just because it names a possible target.
The final check uses the published recordings and never starts another check of a procedure.

A type error rules out each path through the rejected step. Keep the owner's journal for diagnostics only.
Stop before the invalid transfer. A rejected condition excludes both outcomes, but a rejected arm leaves its siblings intact.
Keep earlier switch matches when a later test or guard fails to type-check. A missed pattern bypasses its guard.
An invalid test ends the search. No unmatched path reaches the default through that test.
A missing case or default rejects the switch without invalidating the transfers of its selected arms.
Account for that diagnostic separately after checking the tests. Keep the existing entry and completion proofs.
An empty branch delta has no bindings to merge. A closing loop can still carry exits without a branch delta.
A case after an unconditional catch-all has no direct entry. Its coverage diagnostic rejects no transfer on the selected paths.
Keep the selected writes and expression results. An explicit fallthrough can still enter the later body.
An expansion shares the owner's journal. Keep the enclosing declaration or return when only a nested arm failed.
Restore the last write position with the journal length. A discarded write cannot affect a later condition.
A missing final return does not invalidate an earlier explicit return. Never use a rejected body as a callee summary.

A deferred action checks its own statements in a separate journal. A failed statement stops only the paths that execute it.
Count that failure once in each enclosing journal so the registration itself remains valid.
Keep a rejected step even without a write: it can prevent an earlier capture from reaching a return.
Nested actions pass their counts to their immediate parent. They do not own procedure results.
Save return values before replaying the actions. A storage failure stops recording and cannot publish a partial action.

A procedure without a transfer journal can still stop the caller. Reuse the completion walk for its result initializers and body.
Ask about the call after its operands and defaults. Use the same work list to propagate normal exits.
Foreign and unknown calls keep a possible exit. This analysis does not infer a `-> !` signature.

Each completion walk owns its pending operations. Write each operation into its final slot after the capacity check.
Publish the slot only after all fields are set. A failed growth leaves the old pending operations in place.
Keep the popped operation independent of storage that can grow.
Read only the file, node, condition and label for a node visit. Copy the full operation only when the dispatcher needs it.
For a value proof with no results, failure symbol or cleanup tracking, a single neutral leaf needs no pending work.
Use the same leaf classification when visiting a node. A truth request still evaluates the leaf.
Record a possible write while dispatching the node that can write. Keep the same operator and call checks.

The exit can depend on an immutable Boolean parameter, even when the procedure has no callback parameters.
Bind the known conditions with the same argument cursor as a transfer. Keep them in the demand and its private frame.
An explicit unknown argument, including a tuple projection, masks the default.
A completion walk has no saved callback values. It can forward those conditions through another call without inventing addresses.
The owner's own check still starts without any assumptions about its callers.

For the exit proof, a cleanup registration extends a shared history. A join links alternative histories in the same scope.
The histories in a scope share the same enclosing history. If an arm registers nothing in that scope, it already proves a possible exit to the enclosing history.
At each exit, visit the scopes that lowering leaves. A case or loop turn owns a scope. A statement insertion shares its enclosing scope.
An expansion return leaves only the scopes inside the expansion. Its top-level registrations stay with the caller.
Inspect cleanups in reverse order after the exit operands. A cleanup that stops prevents that alternative from exiting and skips its older cleanups.
Once an alternative completes the scope, continue with the enclosing history. The proof needs only one possible exit.
Use the explicit work list and cache each history's scope exit for success and failure. Each registration and join adds at most one history.
Cache the cleanup body separately so the two exit modes share its preparation.
A shared parameter default can both finish normally and propagate a failure.
Apply its failure to each caller's active cleanups after leaving the scopes of the default.

Jumps and fallthrough run ordinary cleanups. A known failure and an `or_return` failure also run error cleanups.
A return status can use the stable Boolean conditions of the current invocation.
For an unknown status, a possible success path suffices. Adding an error cleanup cannot restore a stopped path.
This proof uses only stable conditions. It leaves the declaration's return obligation independent of the bodies of its callees.

Check loop entry after evaluating all header operands. A fixed array gives its length from its checked type.
During header evaluation, resolve jumps against enclosing targets. Register a loop and its label only for its body and post. A header that does not complete cannot enter the loop.
A zip starts only if each input has an element. A zero-length array prevents entry, and an unknown length keeps the empty path possible.
For a finite loop that must enter, a break can exit. A continuing body or a continue can also reach the end of the loop.
Use these array facts for closure flow. Keep the existing syntactic return obligation.

The post statement runs only after a normal body exit or a continue. Its failure jump requires the operand to return.
If the post statement stops, only a continue from that statement can reach the back edge. Preserve earlier breaks.
An ordinary call that returns a status still supplies an unknown status unless an existing proof resolves it.

An early body check can itself start a `#run`. Keep unanswered ordinary calls in path order.
The transfer replay can record a normal-exit obligation without preparing the callee or applying a call result.
A path that returns a clean value from the owner can discard its obligations.
Require them before reporting a capture or applying another call transfer.
A callee also owes its caller a normal exit, even if none of its results carry an environment.

Replay local writes and control structures under their common pending prefix.
The prefix changes no binding, and every continuing path inside the structure depends on it.
Resolve the prefix before a call inside a private scope asks for an exit.
This keeps body preparation in order without changing how those scopes prove exits.
At a branch with writes, require an answer if continuing paths have different obligations.
Otherwise a stopped arm can add or remove a callback target at the join.
Apply the same rule to the saved operands of a conditional result.
Only a reachable operand contributes an obligation to that join.

The coordinator resolves a required sequence from its first call. It prepares each body only when the preceding calls can return.
Use the existing demands for stable Boolean arguments and recursive exits. A normal exit, once published, cannot disappear.
Revisit the caller after the sequence or at the first unanswered call. Leave the suffix inactive until that call can return.
At a branch without binding changes, a reachable arm suffices. If its obligations fail, replay can select another arm.
The targets of an indirect call are alternatives. Resolve them from the same point in the path.
Putting them in the sequence would require every target to return before the caller can continue.
The completion walk and the private scopes of loops, switches and expansions still ask for exits at each call that needs a body.

A body under check has no usable exit answer. Keep its dependency when a path needs that answer.
A workspace wait resumes the check. If a `#run` needs an active check and cannot suspend, report E7065 before lowering.
An argument that avoids the dependent branch at execution does not validate the procedure for lowering.
A failed body supplies no transfer facts. Keep its diagnostic and make no claim about its runtime completion.
An early demand that needs the failed body cannot validate its owner.
The final pass can still report an escape reached by a path that does not need the failed body.

The presence of an escape cannot decide which earlier calls need an answer.
For example, one arm can replace a known callback through an alias after an unchecked call.
If the call stops, the original target stays unique. If it returns, the join adds an alternative without removing that target.
Assuming that every call returns can still invent writes. Testing only whether some return fails also loses independent diagnostics.
Never publish the result of a trial that skipped an unresolved dependency.

After a call, the pre-call bindings alone cannot prove an escape. The callee can clear a slot or pass an environment back.
Use the typed return and write transfers for both directions. A single `return input` follows the same rule as a longer body.
For a recorded body, replay all returns, even if the body contains no calls.
An escape diagnostic must not fail the body check before replay can check its other exits.

## Known closure targets

An unknown target proves no transfer.
Bind names, omitted defaults and tuple projections against the signature at the call site.
Only a lifted closure entry has a hidden first parameter, even for an empty capture list.
Shift the destination slots after binding. A plain procedure converted to a closure still uses its ordinary slots.

Use the environment record that lowering allocates for the literal. Initialize it when the literal runs.
A copied capture retains that value across changes to the outer local. A reference retains the address.
Pass the environment through the same shared cells as explicit pointers. Bind each inner local to its field
or to the address in that field. This preserves writes between calls and aliases with explicit arguments.

A callable carries its entry and environment together in a header at offset zero.
Copy that header at the read, including the read of the callee before its arguments.
A later assignment changes only the destination. An address of a callable names its slot.
Read the slot when a reference is used. This also resolves a recursive literal assigned after its declaration.

Keep the entry on the backing address. Shared cells translate the address and retain the entry.
Two copies can observe writes to the same environment. A plain procedure has an entry without a backing cell.
Replay each distinct known pair from the same pre-call bindings and saved arguments. Join its completed results.
A missing header or an unusable environment contributes an empty result and a possible normal exit.
A known target that cannot return contributes neither a result nor a write.
The type of the call and the presence of captures in the callee value prove no origin for an empty result.

Each target sees the same initial cells. Join the final value of each cell across normal exits.
If an exit cannot see a cell, it leaves that cell unchanged. This includes an unknown target.
If all returning targets clear the same cell, its old value cannot reach the continuation.
An optional call or a combined environment keeps the old value as a possible alternative.
The solver shares demands for equivalent inputs and keeps the existing rules for combined cells and repeated fields.

## Evaluation order

An argument saves its value when evaluated. If that value is an address, a later read follows the address at the time of the read.
Save each result before the next operand and before cleanup. Collect writes to shared storage after cleanup.
An empty result, an unchanged cell and a call without a normal return are three distinct outcomes.

The test of a loop can write a callback before it decides to skip the body.
Use the completion proof for the result of that test, including the last value of a block.
For a switch on a known boolean, compare the saved subject with each known boolean alternative.
A match must evaluate its guard. A miss bypasses that guard and its writes.
Keep the subject match separate from guard truth during replay. A stable guard reads the
same local as an earlier branch. Its truth can exclude guard failure only after a match.
For an int or untyped integer subject, require checked values that fit a signed 64-bit integer.
Every alternative must complete without writes or pattern bindings and have a checked value.
Otherwise keep the recorded search and its effects.
Do not evaluate expressions to obtain missing values. Fallthrough enters the body directly.
Keep this decision common to the transfer journal and the proof of normal completion.

Coverage and selection are independent. Compare a checked enum member or a copied union tag while checking each alternative.
Use the same replay for complete, partial and incomplete switches. A selector on a value does not name an enum member.
For a union, accept only the single local initialized by the immediately preceding declaration.
The literal `nil` selects tag zero. For a variant injection, require a stored tag or a `#no_nil` union.
In a nullable union without a stored tag, a zero payload selects `nil` even for a typed pointer.
Keep both paths because the source type alone cannot distinguish zero from a nonzero payload.
Match the checker, file, switch node and local symbol. The switch must be the statement itself, its sole return value or its sole initializer.
Arguments, sibling results and nested expressions can write the local first. An insertion or a probe can reuse node numbers.
Keep ordinary replay for references and tests that inspect the payload. A match never restores a path excluded by a guard or a prior test.

An implicit union conversion places the source at the payload offset. A pattern or type switch reads that same offset.
Keep the origin of a captured callback through both transfers, even in a procedure without calls.
A deferred switch reads the payload when cleanup runs. Only a completed return can expose the callback.

Record a conditional operand as one arm. Once selected, its assignments and calls run in order.
Read its value before merging the bindings with the skipped path. Otherwise a fallback that replaces a
local callback and then reads it can appear to return the old callback.
Keep the successful projections of a fallible call in their original positions. Only the failure arm
runs the handler or jumps. The assignment target retains its old value until the expression completes.

An operand can leave the procedure while an earlier operand waits for the same result position.
Assign slots in evaluation order. Start a nested return above the saved prefix, even when its values carry no environment.
Reuse its slots on the continuing path. The invocation owns the maximum live prefix across loop iterations.
Only the selected return publishes its slots. Keep the diagnostic location with each saved value.
If a later operand stops, the saved prefix cannot escape.
Report each distinct operand location once at a completed exit.

A named result starts with the value of its initializer. Record a write before checking the next initializer.
The initializer can borrow an argument or read an earlier result. A later assignment replaces that origin.
Read named results by declaration position. Two results can have the same name.
An assignment finds the last visible declaration. A return reads each slot, including the masked one.
Use one return target per procedure or expansion. Restore its pending operands and result prefix for an inserted body.

An automatic Boolean local uses the same proof as a Boolean argument.
Recompute the proof at each declaration, including an unknown result after a known turn.
A comparison with a stable range index must also set the boundary for the owning loop.
Inside an expansion, follow a direct, same-type index argument through its checked parameter binding.
Each link must remain stable. An assignment or a borrow at either end breaks the proof.
Only active expansion bindings participate. Do not retain an index identity in a returned value.
Record the copy with the checked declaration. Replay it in order, and keep the result in the private frame.
The source must be stable for the whole invocation. The destination must never be reassigned or exposed.
Taking an address or capturing a reference disables the proof, even if the exposure follows the read.
The exposure flags do not say when a reference can write.

One status governs all active scopes on a return. An `or_return` exit always takes the failure path.
For an unknown status, replay success and failure separately. Both paths keep ordinary defers in reverse registration order.
Only failure includes every `#on_error` defer. Independent choices invent writes that no return can leave behind.

## Expansions

An expansion shares the caller's frame. Bind saved arguments to the instantiated locals.
Use the checked argument binding to carry a known Boolean into its expansion local, including a default.
Store the condition in the private copy of the local, just as for an ordinary call.
A nested expansion can then forward the value without searching argument lists or matching parameter names.
A write to the local or exposure of its address disables the proof for the whole instance.
The environment of a new closure lives in that frame. Returning it from the expansion leaves the frame active.
Only a return that leaves the caller can expose its local environment.
Save results before inner blocks run their cleanup. Keep each expansion exit with its writes and registrations.
A top-level defer belongs to the caller's block. An earlier return can skip its registration.
Record registration at the execution point. At each scope exit, visit the possible registrations in reverse order.
Only a history with that registration at its head executes the action. Its other histories bypass the action.
Keep the current bindings, saved operands and outstanding call obligations together until the alternatives agree.
Equal states can share a set of possible history heads. Each head points to an immutable set of older histories.
This keeps a sequence of equivalent choices from copying its entire prefix. A stopped action discards only its own continuation.
Build the combined history and its decision in private. If either allocation fails, keep the previous exit intact.
An exit can belong to an enclosing expansion that outlives the current replay.
The history belongs to the checker. It needs no local in the generated procedure.

At a procedure boundary between transfers, two states with the same cleanup stack and control obligations
can differ in local procedure targets or stable Boolean assumptions.
Keep the alternatives as a decision with a patch for the second arm. Its children retain the earlier decisions.
Never take a product of the possible values of individual locals: their values can depend on the same choice.

Store a change to an aggregate as a difference of callable headers at their storage offsets.
Applying the change must preserve every later write to a neighboring position.
Use the typed selection and the resolved backing places for both reads and writes.
Observe every possible destination of a weak write. Keep whole accesses conservative.
Factor the common suffix of decisions out of both arms. Every write opens the decisions it touches,
so the suffix still owns disjoint positions. Index the changes of each arm once, including nested choices.
Walking the shared subtrees again for each access can itself take exponential time.
Keep all changes of one arm together, even across several locals.

Treat a stable Boolean as one position. A later call can pass the same flag twice, or pass a copy
beside the original. Replacing opposite assumptions with an unknown value loses that identity.
Open the decision when replay reads the flag. Planning the last read only inspects its declaration.
Keep independent flags in separate decisions so that reading them in any order avoids their product.

Opening a choice copies list links. Its arms, changes and observed positions stay immutable.
When paths rejoin, compare those choices by identity. This also finds common suffixes of copied lists.
After an exact replacement, equal bindings with the same choices no longer need a decision.
A later alias can still read a position after its last direct use. Only the replay determines which choices to open.

Run one representative until a transfer touches a differing position. Include indirect reads and writes,
but exclude the copies that save and restore replay state. Run the other arm from the input of that
transfer. A stopped representative can discard only alternatives that agree on all observed locals.
Keep return operands, shared cells, diagnostic sites and blocked control paths distinct throughout.
Separate consecutive cleanup bodies so that a newer action can change the target of an older one.
If a split adds a control obligation, finish that continuation before trying its siblings.
An unchanged obligation already belongs to both arms. Let the siblings join at the next transfer.
Only a reachable consumer can request the proof. A clean return still skips unrelated helpers.

An unknown stable Boolean has two possible values per invocation. Each arm fixes the value
of the local for later tests, argument binding and the selection of saved results.
Use the local identity, including through negation and comparisons with Boolean literals.
Exclude references, static storage and any local exposed to a write or an address operation.
Release a path assumption after its last possible read. Count a deferred read at cleanup,
not at registration. Independent choices with no later reads must share their histories immediately.
Even without cleanup, a later argument or return operand can depend on the arm that ran.
Use the same path replay when a stable test has a later reader in the body.

The adjacent-statement proof is separate. It can prove that taking the second arm excludes
all closure writes in the first statement, even for an exposed Boolean. Restore that path's
incoming closure bindings on the match. Do not infer a value for the exposed Boolean.
Keep only the changed bindings for that match. A previous frame can already serve a different path.

An expansion owns distinct argument slots and private locals. After it returns, a path that skipped
the expansion imposes no value on those slots. A path that entered it can still need them through
a saved alias, a closure environment or a cleanup. Keep the bindings from the entering path when
combining these histories. If both paths entered, compare the bindings, including empty values.
Never apply this rule to caller bindings or shared cells.

When both paths entered and have the same cleanup stack, a private callback can differ even
after the caller discards the result. Keep the difference in the replay decision until a segment
touches that slot. An indirect access through an address or environment also selects the slot.
Replay that segment with each relevant value, including an empty value. Keeping every combination
of untouched private callbacks makes successive independent expansions double the number of paths.

Argument snapshots expire after binding. An expansion exit restores the caller's pending returns,
diagnostic sites and enclosing expression operands. A cleanup has its own expression operands;
only its writes and call obligations survive. Distinct actions still run against their own bindings.
The same boundary applies to a completed declaration, assignment or expression statement.
Restore the enclosing operands and pending results on each normal continuation. A value block
can run a statement between two arguments or two return operands. Clearing all snapshots there
loses the first argument. Keeping the statement's intermediate results distinguishes dead values.

A statement boundary ends the lifetime of intermediate operands. It need not end a replay segment.
Run consecutive straight statements in the installed frame. Give each statement private operand maps
and return the enclosing maps intact. A statement that can transfer control or register an action
still uses the full continuation protocol. Save bindings once at the next control boundary, including
writes through aliases. Stop immediately when a call has no continuation or requests a proof.

The number of simultaneous alternatives determines how many binding buffers the replay needs.
Reuse a consumed buffer only after its last continuation has read it. Keep immutable activation
histories, pending results and caller operands separate from these reusable buffers.
An exit that crosses an iteration must retain its values in the destination arena.
For a call with no binding effects, the first obligation for a demand covers later occurrences
of that same demand on the path. Preserve the order of the first occurrences so a stopped call
can still prevent preparation of a later helper.
An inserted iterator body keeps the lexical return target of the caller, even inside another expansion.
For closure transfers, keep the traversal loops between the caller and the inserted body.
The nearest traversal loop receives unlabelled loop jumps and jumps to the iterator label.
Resolve other labels in the caller. A jump to an outer loop must cross every intervening traversal.
Number replay targets by expanded nesting so that an iterator cannot reuse its caller's loop depth.
Keep lexical jump validation separate: traversal labels and switches are private to the iterator.

## Range replay

Use the first graph only for an exact fixed range with a normal back edge.
Check the journal before skipping a turn. Local copies and constant projections distribute over unions.
An observation can bind temporaries and save several return operands. Each keeps its own result slot.
Require an invariant Boolean guard, a returning arm and a continuing miss before any persistent write.
On an unknown guard, replay the observation on the union of earlier entries. A true guard needs only ordinary replay.
The continuing path can copy direct callback values and arrays through snapshots and literal fields.
Every persistent write must name a graph slot. Reject aliases, calls, hidden writes, varying indices and other exits.
Trust only represented sources. A missing field projection cannot be recovered from the current capture bits.
Move callable headers and capture markers independently. A later call can need either one.
Join the first two entries before propagating their union. A known header beside an absent header needs an unknown alternative.
Every later adjacent pair copies that first pair or receives the same invariant input on both paths.
Require coverage of every callback slot. A discarded projection leaves a hole and forces ordinary replay.
A scalar clip selects one byte at the slot's start. The marker and header both use that position.
Count it as a whole slot for coverage. Keep the original clip when moving the values.
Discard the observation's private bindings. Replay the complete final turn from its exact entry, including parallel assignment snapshots.

For a stable index, a checked equality with an integer constant selects at most one generation.
Use the same equality for a Boolean argument. An expansion can decide whether to register a cleanup from that argument.
On either side of the equality, follow the recorded arm of a compile-time conditional without repeating its probe.
The choice fixes the arm only. A mutable local in that arm still has an unknown value.
Count from the first visited index in the direction of traversal. An inclusive full-width range ends at generation 2⁶⁴ − 1.
Keep the nearest future match seen during replay. A repeated state can skip whole periods up to that match.
Every test reached in the period stays false until then. Replay the match and start a fresh cycle search after it.
Always replay the final generation because it has no back edge.
An equality inside a nested loop sets the boundary of the loop that owns the index.
At a match or the final generation, a direct index selects one array or slice element.
Between boundaries, keep all possible elements. A repeated state can skip generations with different indices.
If the index can change or the bound is unknown, keep both paths.

For a fixed array of callbacks, a stable loop index also determines the element binding.
Replay the first and last visits separately, even when the body never names the index.
A break can preserve the first value. A continue still runs the cleanups of its turn.
At a boundary, bind the value or reference to the visited position in traversal order.
Between boundaries, retain the repeated span so that a cycle can skip a large interior.

## Operator calls

Use the selected procedure for both spellings of an operator. Save operands in evaluation order.
Bind the saved values to the trailing parameter slots. Only this binding reverses the first two operands for `#symmetric`.
A later operand can overwrite a local whose value the first operand already copied.

An implicit setter saves the receiver address before the key and value. An explicit setter receives an ordinary pointer argument.
The value can select the type of a contextual key. Inspect its type in the same argument scope as the selected call.
Keep compile-time results and prepared calls. Apply runtime reads, writes and nested returns only after checking the key.
Keep the effect check of each selected operator in the argument scope.
When the operand is checked again, rebuild its runtime flow without checking those effects again.
Restore reachability after inspection. A nested return ends its runtime path even when write tracking is off during inspection.
Reordering closure steps alone leaves dead-write diagnostics attached to the wrong writes.
A literal probe selects a parameter type. Its borrowed bindings can already include writes from a later operand.
Leave escape checks for returns in that literal to the selected call.
An indexed address returns a place. A getter returns a value, even when the caller uses a field of that value.
A compound indexed write saves the address and key once. It reads the receiver after the key, updates the getter result and calls the setter last.

## Origins and storage

Use the argument positions and the reachable storage cells as input positions.
Give two pointers into the same local one storage cell with distinct offsets. Use the same cell for an aggregate and its fields.
Apply reads and writes in order. A write to one definite position replaces its value. A possible write keeps the previous value too.
When an address comes back, translate its cell number and preserve its offset and repetitions.

An individual pointer to a callback can expose the order of its neighbors through indexing, even after another call forwards it.
Keep the physical offsets of all slots in a shared cell. Repeated arguments keep one address.
A checked, stable pointer index shifts that address by the element width before the read, write or address transfer.
Keep the pointer value across evaluation of the index. An unknown pointer proves no local address.
Keep an unknown alternative if the shifted place does not fit in its backing cell.

An unproved pointer index can reach the elements of a fixed array when the saved address names an element of that type.
Use the typed layout to identify the containing array. Do not treat adjacent record fields or column storage as an array.
Keep the array bounds on this proof, even when the saved address names an interior element.
Use repeated spans for the candidate places. Keep an unknown alternative because raw pointer indexing does not check the array bounds.
A read joins the candidate values. A write keeps the previous values and adds the possible new values.
If a proved offset takes some candidate addresses outside the backing cell, keep the translated positions that still fit in their typed array.
Keep an unknown alternative for the other positions.

A recursive body can use a canonical slot order when its checked journal only forwards exact callback pointers or reads their slots.
A direct dereference reads the slot named by a parameter. It does not expose the distance between slots.
The proof accepts direct self calls and control branches. An index, a projected address or a call to another procedure defeats it.
Map the distinct slots in first-use order. Move their origins and headers with them, then translate returned addresses and cell contents back.
Repeated arguments keep one slot. A slice, a whole-record pointer, a nested alias or a set of possible offsets pins the cell to its physical layout.

A record passed by value copies its pointer fields. The pointed cells remain shared.
Keep each address in a header at the field or array element offset, as for a slice.
Follow the header only at the read or write, including each implicit dereference of a promoted field.
A reference to a slice addresses its descriptor. An element selection loads the descriptor to find the backing cell.
Replacing the descriptor changes later selections, while a copy of the previous descriptor keeps its original backing.

A fixed `#soa` array or `#aosoa` tile keeps origins and headers at physical column offsets.
An indexed field and a direct column index name the same cell and offset.
Gather a row into record offsets when it becomes a value. Scatter those offsets on a row write or a literal entry.
Use one span per field to represent a range of rows. Never visit each row in the range.
An unknown lane keeps the previous value on a write. A known lane replaces only its selected fields.
A whole array alias keeps the column layout visible across calls. An isolated callback pointer still names one slot.

For a loop over fixed column storage, save the backing place at entry. A temporary array keeps its own storage across turns.
A value binding gathers a row snapshot. A reference binding projects fields into the backing columns and scatters whole-row writes.
The row reference has no address. The address of a field keeps the same projection as an index into its column.
Reuse one span per field for the possible lanes. As with contiguous arrays, a repeated reference does not prove a definite lane write.
Zip loops accept fixed columns as ordinary arrays.

A loop over a column slice saves the descriptor at entry, like the lowered loop.
Only the length header bounds the number of turns. A column pointer can change without changing this length.
Gather each value from the saved column pointers. A row reference keeps those pointers for field reads, field addresses and row writes.
Rebinding the original descriptor does not redirect a row. A write through a second view still changes the backing storage.

A callback passed by value can write through its environment, including when a record contains the callback.
Record procedures that take a callback or an address that reaches one. An erased value alone gives no callable entry.
A cycle can acquire an address after one member already has a callback value.

Separate variadic arguments form one temporary array. Intern its type during checking so replay only reads published types.
Place each snapshot at its element offset. Publish the temporary array only after the last element fits.
Reserve the last cell after following all caller aliases, including headers in the elements.
Only the call owns this cell. A spread slice keeps its original backing and publishes writes to its owner.

For a fixed set of aliases, each output position depends on a union of input origins.
Ask which outputs carry one origin at a time. Use the existing spans for repeated field positions.
Combine the answers at the call. A call that receives no marked value can still change an address or clear storage.
Fresh environments in the callee have a separate owner. Check them at that owner's return.

## Recursion

Keep one demand per concrete procedure, alias layout and input origin.
Include literal Boolean arguments in the input ports. A recursive call can use a different literal to reach its base case.
Bind an omitted Boolean literal default from the checked call signature. An explicit argument always replaces the default.
A direct argument read can forward the caller's Boolean proof to the destination parameter.
The read can use the proof at call binding because the parameter cannot change between operands.
Use the same truth proof for an `if` that tests the parameter, negates it, or compares it with a Boolean literal.
A write, a reference capture or exposure of the parameter's address disables that proof.
Do not infer a fact for a mutable local from its initializer.

At replay, the same parameter proof can select entry to a condition loop.
An immutable true condition leaves only the recorded breaks as normal exits.
A continue and its post statement feed the back edge. A false condition skips the body and the post statement.
A post statement that stops without a continue cannot feed another iteration.
Conditions outside the existing parameter proof keep their recorded evaluation and paths.

For a copied Boolean switch with literal alternatives, restrict the recorded search using that same proof.
The subject is fixed for the search. Only a matching alternative evaluates its guard.
A guard that fails keeps its writes for the next test. A fallthrough enters the next body without a test or guard.
Keep the recorded search when the subject or an alternative is outside this proof.

Enqueue a new demand once. Subscribe its callers to changes of its normal exits.
A recursive edge starts without a normal exit. A real return can make the edge reachable.
Publish only the results and final cell values that reach an exit. Revisit the callers when those facts grow.
The work list replaces recursion on the compiler stack.

An unbounded call chain can pass a pointer to a fresh local that contains a pointer to the previous local.
The number of reachable addresses then grows even when no input carries a capture.
Keep the owner's cells distinct. Name other cells by procedure, type and position among the fresh cells exposed by that invocation.
Use the same rule for a private argument array or receiver. Repeated references to one local still have one position.
Two branches that build the same list with different local names then ask the same question.
The number of fresh positions cannot exceed the number of locals and the temporary argument of the call.
Only a new cell at a position can age the previous cell there. A helper that just forwards a pointer preserves its identity.
Keep the new cell separate. Also preserve each exact address bound to a parameter of the caller.
That binding distinguishes the predecessor of a new list head even when both nodes come from the same procedure.
Each parameter protects at most one cell. A choice between several addresses cannot protect a growing list.
Combine the remaining earlier cells at that position.
An address into a combined cell cannot prove a replacement. Preserve the old value on a write.
On return, translate the address and the final contents back to every contributing cell. Preserve the field offsets.
This is the recency abstraction of Balakrishnan and Reps, applied to the call stack (SAS 2006, DOI 10.1007/11823230_15).

A replay starts from the original arguments. Inside that replay, an exact write replaces the previous value.
Between replays, join only completed exits. A new exit can expose a capture that an earlier exit cleared.
When the first completed exit has no captures, wake its callers too. Before that exit, no path continued past the call.
An empty result or cell on a completed exit contributes an unknown address when another exit supplies a known address.
Apply the same rule to a missing header at each field, including a callable header.
If every exit lacks an address, keep the result empty. An unknown address proves no transfer or definite write.
Publish the unknown address and wake consumers even when the new exit adds no known address.

An aggregate field carries the union of its possible backing addresses. A growing list of addresses is one field.
Keeping every earlier prefix as another field makes a recursive slice retain a triangle of redundant addresses.
Match the field position and projection first. Share the immutable addresses already published for that field.
Preserve each distinct length, extent, offset and repetition. Keep a missing address separate from a known empty view.

Discover callees before resuming callers. On a chain of suffix slices, the last suffix can then answer before
the first caller resumes. A cycle still publishes its ordinary exits without waiting for its own answer.

A rotation and a swap can permute all parameters of a recursive procedure.
With sixteen scalar parameters, eight captured values produce 12,870 distinct subsets.
The result can depend on only sixteen positions. A key that contains the full subset spends memory on combinations with identical transfer rules.

An entry describes what invoking a callback can do to other callbacks. Its origin answers a different question:
can the value itself escape? A local call also needs its entry to prove that execution stops.
When passing arguments, keep the entry only if the signature or the environment can carry another callback.
Otherwise a rotation distinguishes every permutation of equivalent scalar callbacks.
A call through a parameter with no such entry retains a possible normal exit.
A filtered entry remains an unknown alternative if the value carries other headers.
The other headers can describe a different target at the same position, including in an array.

Retain an answer in the solver's arena. Discard its temporary bindings, branch journals and snapshots after each evaluation.
Keep an exit observed inside a loop beyond the lifetime of that iteration. A storage refusal must stop publication.

Build the alias graph privately until all shared cells and the variadic array have positions.
Give a new demand its number and queue slot only when its first subscription also fits.
Keep the previous reply until every output belongs to the solver. Wake callers only after that change.
Reserve space for all results and shared writes before updating the caller, including an expanded call.
On refusal, keep the first storage diagnostic. Discard the unfinished evaluation.

An assignment with several targets replays their closure effects in order after the sources.
Exhaustion of warning storage does not discard those effects.
If required storage fails, keep the first diagnostic and stop replay before resolving or writing another target.
Discard temporary target and operand maps on every exit.
