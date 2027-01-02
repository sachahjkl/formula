# Compile-time execution and the build program

## Purpose

A formula program runs formula code during its own compile: to compute a table, to generate code from a description, and to drive the build itself. The build program is a formula program: no second language describes a build. During the compile, the build program receives the messages of the compiler (a declaration was typechecked, a procedure was generated, a phase is complete), inspects them, and adds code. This is the form of Jai.

## Inspection at a call site

Recursive procedures and linked records need a stable reference when a name changes or a template becomes concrete.
`#this` binds to the checked procedure or the record whose fields are being resolved.
`#procedure_of_call` keeps the procedure symbol selected by the ordinary call checker.
The call and its arguments have no runtime effects. A symbol number identifies the target only during compilation.
Call inspection can create a signature that the checker retires when the inspection ends.
When the directive produces a value, activate the selected concrete procedure before binding its symbol.
Keep its original scope and signature. The ordinary body pass can then check it, and emitted references can reach it.
A type-only inquiry or probe does not activate the procedure. Inspection does not execute an omitted default.
Use a procedure address in scalar IR and a procedure relocation for each static field or element.
Repeated selections, imported constants, aliases and values returned by `#run` must all point to the same concrete procedure.
Keep the checked overload choice. Looking up the group by name loses that choice.
A run can read an aggregate before the ordinary value check binds its elements.
Use the field or element type to bind a requested procedure in the declaration's scope.
Keep the literal lazy. Lowering and image emission only read completed bindings.
The checker and the image writer read the same bound procedure or saved constant value.
Resolve aliases the same way for scalar and aggregate relocations. Only a nil procedure needs no relocation.
A call node names its callee. That symbol cannot stand for the call's result in static data.
A type query binds local procedure literals and their synthesized values in declaration order.
A local alias of `#bake_arguments` or `#procedure_of_call` names the concrete procedure, even before its body is checked.
Resolve injected operators in a baked procedure with the same requester scope as an ordinary specialization.
Keep that scope in the bake cache key, the cloned file and the procedure name.
The specialization owns its bound values once the checker publishes it. A lookup or a refusal drops only the
temporary values of that request. A nested check can publish other values between them. Never rewind the value table.
A module bake and a local bake must read the same projected constant. Keep the target and byte offset of each address.
Compare baked objects only after both serializations complete. A storage failure stops the lookup.
Complete the mangled name before publishing a baked specialization. Report a storage failure once at the bake site.
During ordered replay, a local `#bake_arguments` declaration has the same lifetime as the procedure it selects.
An unresolved local bake still shadows an outer declaration. A probe cannot use that outer declaration in its place.
Reuse that selection only for the same concrete syntax and bindings. A different site still evaluates its own arguments.
Reuse that symbol for the same declaration and specialization when a required input calls the alias.
Check the selected body only when the input needs it. Keep the lexical scope and specialization bindings with the symbol.
When an earlier constant becomes available during replay, read its value from the rebuilt declaration scope.

An explicit run in a baked argument supplies a key, just like a required constant argument of a call.
Check the result against the known parameter type before interpreting it.
If the declaration omits a parameter type, infer it from its default in the declaration scope with the current bindings.
If the run is nested in an expression, the constant reader determines which values the key needs and in what order.
It does not request runs in branches it does not read.
Type and length queries need this key. An ordered inquiry requests its missing input from the caller instead of running it in the probe.
Replay the key in the bake's declaration scope. A call in a later key uses the earlier local alias selected in that scope.
An inspected result type does not bind the run's arguments. Mark the run as unevaluated so replay checks the arguments again.
A group inspection can defer a key. The decision evaluates it with the group's private effects.
Refusal discards those effects. Application uses the accepted decision without repeating its runs.
Compare keys in their parameter representation. For `any`, use the ordinary conversion in a private view during lookup.
The new header and payload need fresh object IDs. Reusing an existing ID can turn a link to an old object into a cycle.
Compare the entire graph, including shared links. A mutation can make two earlier keys equal. Select the first match in publication order.
Keep the converted box only for a new specialization. Convert before a constraint or the specialized body reads the value.
If the run already owns its result, keep its slot and payload unchanged. Give the specialization a separate slot for the converted value.

A literal used as a key can be folded several times before a declaration is available.
The attempt owns the bytes of a fixed aggregate without addresses. A nested literal can release its storage after the copy into its parent.
Keep the bytes only when a projection or a new specialization publishes the literal itself.
An `is_constant` probe only needs the verdict. It releases the literal when the probe ends.
If a probe creates a specialization, its private values and objects share one lifetime.
Keep them together when an ordered input publishes the declaration. Otherwise release both, including any private `any` header.
A fresh literal already owns the copy that the header needs. A reference to an existing value still needs a separate copy.
Return each temporary object separately. A later element can already have published a run, a note or an independent constant.
Prepare every literal in a publication before transferring ownership. A refusal on the last payload must leave no earlier box orphaned.
Preparation appends a contiguous range of type identities. Remove only that range on failure. Signature checks can already have appended other identities.
Advance the retained declarations and the published value count together. A failed transfer leaves the probe responsible for the whole unpublished suffix.
Report a storage refusal at the outer constraint call site as soon as it is stable. A retry can produce a second diagnostic for the invalid callee.

An omitted `#caller_code` parameter binds the original call as a `Code` constant in each expansion.
Its text and source offset refer to the caller, even when the template comes from another module.
The parser keeps the span of each argument expression. The call's argument list preserves source order.
A named argument contributes its value expression without its label. An omitted parameter contributes no argument.
`call.arguments` projects these expressions as a constant array of `Code` values.
The file and node identify each expression, so nested calls need no second parse.
Indexing requires a constant: the compiler resolves the selected syntax before lowering.
A direct `#run` of an expansion needs storage for its parameters and temporary values.
The interpreter owns only the locals allocated while checking the operand.
The caller's runtime locals remain outside that range.

`#filepath` uses the directory of the same output path as `#file` to preserve path remapping.
The IR builder knows whether it serves the interpreter. It supplies `#compile_time` there so one checked body serves both executions.

## Constraints

- **The output is a function of the inputs, byte for byte.** modus names each module by its hash, and its build is reproducible (property 11 of modus). Compile-time code is a part of the compiler: it must not read a clock, a path that the build did not declare, the environment, or the schedule of the threads.
- **The compiler is a stage of the bootstrap of modus.** Compile-time code runs in the compiler, on a Linux host and as a module of modus. So it runs in an interpreter of the compiler, not as code of the host.
- **No cost when unused.** A compile with no `#run` and no build messages does not start the interpreter and does not stop at the barriers of the phases.

## The three forms

### `#run`: execute any code

`#run expression` runs the expression at compile time and puts its value in the program as a constant.
The destination gives untyped literals their context. A typed operand must satisfy the same assignment rule as the expression without `#run`.
When the value of a `#run` argument needs its destination, select the parameter before executing the run.
A rotation of an untyped integer takes its width from a selected concrete parameter.
The result of a value block or a conditional can need the same context as a shorthand literal.
A probe can check the expression without executing the run. Use the context-free numeric type for exact matching.
Keep an untyped number available for inference until the parameter supplies its width or floating-point context.
For a specialization key, a candidate can fold the checked operand in its own context.
Keep that fold private. A rejected candidate must leave the run available to the next candidate.
If the key requires execution, collect the unresolved requests before executing anything.
Keep each request local while checking the candidate's independent arguments and constraints.
Before publishing any request, exclude a candidate if a required key must read a runtime value even after its pending run completes.
Use the argument check to distinguish value reads from type and fixed-length inquiries.
An unresolved condition does not require either branch yet. A run owns its inputs, and an optional bake can keep a runtime argument.
Leave the diagnostic to the real binding or group selection.
Keep binding independent arguments after the first missing key, in parameter order even for named calls.
Binding order does not select the next run. Among independent required keys, request the first explicit argument in written order.
Use the enclosing argument's position even when the fold requests a nested run or a local initializer.
An unresolved Boolean or string run can supply a whole required argument. Its type check must succeed before the request.
Resolve prerequisites first. Keep the same order for direct calls, groups and signature inquiries.
In a direct call, inspecting a later argument cannot advance its signature decision past a required run in an earlier argument.
Use any result type that the inspection can establish without a decision. Leave the decision with the run that needs it.
If the inspection cannot establish a type, keep checking independent arguments. The ordinary argument check still owns the missing type and its diagnostics.
Read references from syntax nodes. A selector names a member, and a bare type can name an alias that also names a runtime parameter.
A pending modifier invalidates conclusions about its bindings. It cannot change a clause that reads none of them.
A literal refusal can include a literal diagnostic string. Inspect both forms without executing the modifier.
A literal rejection from `#modify` needs no interpreter. Test a `where` clause only if its inputs are available and no pending `#modify` can change them.
Use the canonical value of each known key, including floating-point values and both words of wide integers.
Keep an unbaked optional parameter as a runtime binding in the predicate. Its type is known, but its value cannot satisfy a constant predicate.
For a predicate with a pending key, only inputs read by the constant fold can prevent a decision.
A runtime value read rejects the candidate if no missing input can avoid the read. A pending condition can still short-circuit it.
If a nested `compiles` or `is_constant` probe reads a pending key, its answer is unknown until the retry.
Keep the probe's locals and runtime reads private. Only the dependency on that key belongs to the enclosing predicate.
For a pending condition, a known false right operand of `&&` or a known true right operand of `||` fixes the result.
Use the same constant rules for literals, names and aliases. Inspect the right operand in isolation.
Never run project code or publish a dependency to prove that result. Keep an unresolved operand for the retry.
An ignored probe can check its operand, but its pending key cannot change the enclosing result.
Keep diagnostics for invalid operands. A provisional answer cannot accept a specialization.
A short-circuited branch cannot keep a rejected candidate in key selection.
Leave checks that depend on the missing value to the retry. Do not bind a substitute value to build a signature.
Only the caller can supply a key. Compare requests within the current overload priority.
If a known parameter requires an array borrow, defer the whole candidate, including its request.
Keep an undecided conversion at its current priority until its inputs are known.
Try concrete borrows before polymorphic borrows. Retry the latter in declaration order with the same key checks.
Compare requests by the supplied argument, even when two declarations put its parameter in different positions.
Inspect group arguments for their types without executing their runs. Even a typed run can precede an inevitable conflict.
Nested calls own their argument checks. In an ordinary call, evaluate earlier typed arguments before a common key. An inquiry skips those ordinary arguments.
The remaining candidates at that priority must agree on the first requested argument, execution and destination in written order.
If two candidates with settled constraints already require different destinations for any one argument, reject the call before executing a common prefix.
An unresolved predicate or modifier can still remove a candidate. Allow common earlier requests, then check its constraints again.
Keep only caller types across probes. Discard the requests of rejected and deferred candidates.
Retry selection with the completed run. Conflicting destinations need an explicit type.
An inspection needs the same required value keys as an ordinary call.
For numeric, boolean and string keys, let the constant fold identify the first missing run.
An inspection replays only the requested run in its checked type.
An ordinary call reaches that run through the argument checker. This preserves the order of the explicit runs in ordinary arms.
Type conversions keep the argument's run policy. Nested procedure calls own their argument checks.
Leave later runs to the next request or the final binding. Both checks reuse completed runs.
If selection already knows a key, finish its deferred typed argument in written order with the other arguments.
Only active operands contribute requests to the key fold. Checking a string join must still reject runtime text.
Argument inspection checks the join before the key fold. Discard its provisional request, since the join can be in an inactive branch.
Check the right operand even if the left needs a run. A runtime string on either side still makes the join invalid.
An ordinary argument can join strings from explicit runs. Its type check can defer the join until it checks those values.
Direct inspection reports E5009 for a join with a runtime string. A group can reject every candidate and report E4011.
Keep each request private until the other arguments match.
An unavailable optional key stays a runtime argument during inspection. In an ordinary call, a pending explicit run can still supply its key.
For `typeid_of` and `#procedure_of_call`, evaluate only the requested key in its parameter context.
Keep runtime arguments unevaluated. A probe such as `compiles` or `is_constant` cannot start a run.
A `compiles` probe inside a type inquiry borrows its lexical scope. Check the probe's calls and specializations as outside the inquiry.
For `compiles(#run expression)`, check the run input without executing it.
A local constant declaration in `compiles` checks the inputs to its runs, even if the block does not use the constant's value.
Check the element of an empty computed array too. A fixed length or a type query does not read its operand's value.
An `is_constant` query can inspect an unevaluated run without diagnosing its runtime inputs.
Give each speculative check one request: an explicit query, a contextual argument, a group signature, an ordered operand, or a predicate dependency check.
Select the request with an enum. The bootstrap seed can check an enum switch but cannot emit a type switch.
Keep the signature and operand state with their callers. A retry uses the same state and a fresh rollback boundary.
Keep one rollback boundary for these requests. A compiler refusal survives rollback and invalidates the probe.
Only explicit queries record operand references. Within these queries, `is_constant` leaves diagnostics in the caller's diagnostic mode.
An ordered operand probe can return a required argument key or condition. Only the original checker can execute it, after rollback.
An ordered probe also requests a constrained call decision at its call site, for a direct call or a group.
Replay group selection in the caller's scope. Inspect each candidate before deciding it, and apply only the accepted decision.
Finish key agreement before replaying a decision that needs those keys.
If a refusal exposes a later candidate's key, return that demand to its initializer's scope.
Do not treat an unfinished decision as a nonconstant argument. If no candidate matches, report the error at the group call.
The discarded check cannot consume a caller's pending write or mark a caller's pattern binding as used.
The final check records the uses that its operand makes.
Each probe owns the slots it allocates for folded local declarations. Release only these slots when the probe ends.
An independent evaluation can publish a value between two folds. Its index must stay valid.
The polymorphic argument table stores three columns at the same row indices.
A procedure instance or a bake cache entry owns its argument rows. Release them when the entry is removed.
An instantiated or partial record also stores the row range in its type declaration.
Keep those rows even after removing the record from the instance cache. A type ID can still refer to the declaration.
Procedure aliases, groups, annotations and nested scopes refer to symbols, types or captured values. They do not own cache rows.
Release ranges by owner, not by the start of the probe. Ordered execution can retain a cache entry while discarding its neighbors.
Reuse free ranges without moving live rows. Rollback must not need memory to return a range.
If an ordered replay publishes a procedure, its captured constants must survive with the procedure.
Keep their identities on the concrete declarations. Never use a shared initializer or a computed iteration as a cache key.
Explicit runs keep their own execution and publication rules.
A captured run can supply an untyped scalar. Keep its inferred type until a use supplies a destination.
A probe can know the type before it binds a conversion or a call for execution.
Replay the requested initializer in its declaration scope with the same input checks as the original declaration.
Reuse its published value for subsequent inspections and the final binding.
A captured initializer or a call with `#modify` can wait for a declaration during operand inspection or the final check.
If the peer type is pending, resume selection when the declaration arrives.
Once a workspace waits, block new runs before execution, even for typed operands.
A retry can reuse a published value without its discarded effects. It can also repeat a change to another workspace.
Local constants can request execution directly, so an expression check alone cannot enforce this rule.
The same declarations must give the same result and effect order across workspace waves.
An initializer can read an earlier deferred run, directly or through a local procedure.
Keep this dependency with the inspected declaration. Only a use of the declaration requests the earlier input.
Resolve one dependency per inspection so an unused initializer cannot advance its effects.
After a prerequisite finishes, a constant argument can still need the local run that depended on it.
Keep that run's request at its declaration. Signature inspection passes the request to the owning operand without executing it.
Replay the original initializer with its lexical bindings. A constant argument's use supplies the demand, not the scope or identity of the run.
Failure to fold a checked run operand is not a constant-initializer error. The run can still supply the value during replay.
A folded local that needs a pending run carries the same dependency until its initializer can fold.
Inside a requested input, a variable can have a known type while its initializer still needs a value. Keep that dependency across the block.
A published run already owns its checked result type. Rechecking its operand can repeat nested effects after the probe restores inner annotations.
A skipped constant operand checks local initializers in declaration order. It retains their names and types when a run cannot supply a value.
Keep folding pure initializers for diagnostics and for later declarations that need a known value.
A fold that reads an unavailable local value stops without requesting execution. A skipped scope cannot replay an ordered input.
An ordered operand probe resolves a compound literal's declared type without checking its values.
Use the ordinary type rules, including the bounds, source type or indices that supply an inferred array length.
If a lower bound is not available, wait for it before requesting an upper bound.
Leave initializer checks and their effects to the real operand check in its original scope.
An ordered replay can inspect a local procedure's signature without publishing a body.
If the input calls the procedure, its declaration and its captured scope belong to the same concrete body.
A procedure can depend on earlier declarations. A later one cannot contribute to its environment.
Keep the lexical declarations needed to bind a procedure during replay. A provisional symbol index expires when its probe ends.
After a required input finishes, retain the declarations that were visible when it ran.
A call with no parameters can check a body without changing a table count. A literal input can precede a later call.
Each later inspection borrows the retained signatures by syntax node.
A later execution can reach a procedure in this prefix. Keep its checked body and captured declarations together.
If a captured run has a procedure type that the probe created, request its initializer by syntax only.
Resolve its type again in the declaration scope during replay.
When an evaluated local constant holds a procedure from an earlier run, activate the stored target as for a direct reference.
Keep the constant's checked type and the identity of the target. An unevaluated read cannot activate it.
An unreached signature stays outside the ordinary body pass. No probe can roll back a declaration published by an execution.
For a local polymorphic procedure, the syntax node owns the template identity. The template has no body to check on its own.
The existing specialization cache owns a retained instance's signature and concrete bindings.
A replay can retain a signature without checking its body. A discarded trial cannot keep a cache entry.
A lambda's result belongs to its specialization. An empty provisional signature does not establish a void result.
When a type inquiry needs the result, infer it in the specialized declaration scope without executing the lambda.
Keep the body available for the ordinary check. Only a required input can execute the body or publish its effects.
Replay a key needed by the result type in the specialized body that declares it.
If an insert declares the key, replay it at that declaration in the same specialization.
Keep the completed key with its fragment so later checks reuse the value.
Keep its value on that specialization. A later body check reuses the value and executes the other active runs in order.
If an explicit run needs the lambda's value, defer the run itself when its result inspection needs a body key.
This keeps the body's written order when the caller later requests the run.
A direct call and a selection by `#procedure_of_call` use the same instance for the same key.
Resolve each modifier before looking up its rewritten key. A cached signature does not replace a site decision.
An ordered type inquiry can inspect a procedure selection even when the template comes from outside the operand.
Keep a provisional selection inside the probe. Replay the selection in its lexical scope when a required input uses it.
A decision that needs execution belongs to the inquiry's real check. Speculative checks cannot publish its effects.
For a direct constrained call, replay just its decision at the call site when inspection needs execution.
Later inspections read the accepted decision by its existing site and key. They do not reuse the probe's procedure symbol.
An unrelated procedure selection cannot discard the pending initializer of a local constant.
An evaluated use can activate a retained signature. Check its body in the template's declaration scope with the saved bindings.
Install the instance parameters after the current captures. Their names shadow homonyms in the declaration scope, even when replay completes a captured value.
A replayed input binds the procedure literal it calls or reads through an alias, even when an earlier input retained only its signature.
Bind the reached procedure in the replay's lexical scope. Other retained signatures stay unevaluated.
Use the same ownership rule for signatures with parameter defaults. Do not copy their fields between procedures.
The number of retained declarations, signature types and fields grows with the written sites, independently of the number of replays.
Let the ordered inquiry own requests for local initializers. A sum of local names must keep its normal dependency order.
Only a key with a nested run needs an extra direct signature check. Apply a completed constraint decision once.
Each active expression probe owns its binding tables and expression stacks. Nested probes can read their parent's prefix.
On the first write, a borrowed body detaches its tables. Restore the program bindings before releasing the probe's storage.
Only captured values and declaration scopes can outlive a probe. Never rewind the program arena across a publication.
When a probe reaches a retained literal, compare the new suffix against the last shared prefix.
The identity and order of each captured declaration stay fixed. A deferred run can acquire its published value once.
Only a result of the same initializer in a concrete scope can complete the capture.
A probe can lend a folded result to that capture until it publishes or discards the declaration.
A different binding requires a new suffix.
Preserve the relative order of constants, static locals and type parameters. A fresh binding number alone does not change lookup.
Keep a nominal identity for each local type in a concrete scope. All signatures in that scope must use the same identity.
A second check still validates the declaration and its defaults. A saved identity alone proves no effect has occurred.
The body that requests the operand owns pending nominal declarations by file and syntax node.
Allocate the index only when a query saves its first identity. A list scans all earlier declarations on each miss.
Store only type IDs in the index. A borrowed checker starts without an index so it cannot consume its caller's entries.
Generated files and cloned nodes separate expansions, insertions and unrolled iterations. A new body check starts with no pending declarations.
Only a direct ordered query borrows this owner. An independent predicate cannot consume its entries.
The ordinary declaration consumes the entry and checks its layout again in the live scope.
Reuse the declaration's own member range and index. No syntax annotation supplies the identity.
During replay, checking a local signature cannot complete its parameter defaults.
If the selected input omits an argument, check that default in the declaration's scope before executing the call.
The retained procedure owns the checked default and its annotations, just as it owns its body.
Check the other defaults once at the original declaration, even when every call supplied the argument.
Do not reset a shared table to reclaim a declaration. An unrelated specialization can already refer to its entries.
The conditional checker selects compile-time branches in their lexical scope.
An ordered replay rebuilds block bindings while an executed input can publish a checked helper.
The helper keeps its permanent local numbers. Never move a checked declaration to remove a gap.
Allocate temporary bindings downwards within the physical local table. Keep each loop's slots in source order.
The permanent prefix stops at the lowest live temporary slot. The gap belongs to neither range.
Each child borrows the parent's prefix and temporary range. Restore borrowed flags before releasing the child's slots.
Workers retry on the coordinator. A storage refusal stops both allocators.
A run can inspect a temporary binding's type, but cannot read its runtime value.
If a local type needs a run to finish its layout, retain the request with the type.
Replay the run when the inquiry needs the layout.
Only the final check can publish references to the rebuilt bindings.
The first probe checks closure captures. During replay, rebuild the signature only.
Lifting the literal again can leave a retained capture pointing into the released suffix.
Restore the owner of a promoted field with the identifier's annotations. Its local number lives in the syntax node.
Inspect an argument in its caller before checking overloads. Defer the value when an untyped run still needs the parameter.
The enclosing call owns the checked calls in a block. Rechecking those calls for every candidate multiplies the work at each level.
Arithmetic operands can also acquire a type after selection, including a symmetric operator or a primitive numeric conversion.
Keep an untyped number under `#run` or the selected arm of `#if` available in either operand position.
For primitive arithmetic, a floating peer sets the calculation type before a run saves its value.
An untyped conditional can hide that run in either arm. A concrete arm fixes the conditional's own type.
Use the same type inquiry for the conditional and its peer. A direct modifier assignment can prove the result without running the modifier.
Check the operands in source order. A floating peer also supplies the context through untyped arithmetic around a run.
Carry the pending peer through the ordinary result walk. Ask for its type when a run needs its calculation type.
An untyped integer peer leaves the outer question open. A concrete peer or an operator with its own domain closes it.
Use the ordinary type inquiry in the peer's lexical scope. A later constant can supply its type without supplying its value.
A value block passes the question to its result after its declarations. A compile-time choice passes it only to the selected arm.
A conversion or a free operator owns its operands.
Keep pending peers on the bounded operator walk. A run-free chain never needs an inquiry about its suffix.
Keep one scope checkpoint at each crossed value block. A proven untyped integer needs no pending peer.
Do not execute a condition or a run to prove a peer type.
If a compile-time choice withholds the peer type, use ordered replay for its required inputs.
Replay the choice in the peer's scope and retain its selection. Leave the selected value to the operand walk.
A numeric context selects the calculation domain of an untyped run.
It does not require the run to return that type. The operator or the conditional still checks the common type.
Converting a saved integer cannot recover the fraction in `(#run(1 / 2)) + 0.0`.
Keep an untyped float untyped. A concrete peer supplies its own precision.
Check both orders like ordinary arithmetic: integer saturation has no floating operation, and typed integers keep their type.
Inspect only the missing peer type. Leave the values and their effects to the ordinary operand walk.
The result type of a free operator says nothing about the range of its parameters.
First let the ordinary operand inquiry settle the prerequisites of the peer. Their effects precede the numeric run.
A known peer needs no further inspection. If the inquiry finishes without a type, inspect the conditional results in their lexical scope.
A wait, a compiler refusal or a depth limit interrupts the inquiry. None proves a name absent or permits a second inquiry.
Use a parameter only when the possible overloads agree on its type and position.
An absent callee rules out its branch in a complete scope. A deferred modifier can still return a primitive.
Inspect the modifier's cloned frame only for independent writes to type slots.
Use the checked local identity and the resolved type of each source. The last direct write to each slot wins.
Require a single final decision that cannot write the frame. A literal or a separate run meets this condition.
An optional string literal cannot change the frame. Stop if the diagnostic can write a slot.
Require a write to each unbound result. A bound result retains its type until a direct write changes it.
For a two-arm `if` with a separate run as its condition, compare the direct writes from the same frame.
Each arm must write the same slots once and resolve each slot to the same type.
The separate run cannot change those slots. Its value and effects are still required in operand order.
An ignored standalone run has its own frame. Its effects give no evidence about the result type.
Keep the original inputs unchanged during inspection.
Stop on aliases, other branch shapes, deferred writes, new declarations, missing bindings or incomplete checks.
Only the signature can supply a peer type. Leave the decision, its effects and the procedure body to the selected call.
Primitive comparisons follow the same rule with or without a visible overload.
The ordered inquiry follows the result through runs, value blocks and selected branches.
Settle only the keys and branch choices required to determine the peer type.
The selected signature can supply a numeric width without running its modifier.
Use the ordinary group ranking to find that signature.
If a modifier can refuse its candidate, require the same result type from each reachable fallback.
If a fallback needs another key, leave that key to the ordinary call.
A required specialization key can read a local constant. Replay its initializer in the scope of its declaration.
If the probe can read the condition without execution, inspect only the selected branch.
For an unknown condition, compare the possible operator parameters without executing either branch.
If they disagree on a type that can change the left integer calculation, settle the required choice before evaluating the left operand.
Leave unrelated conditions and modifier decisions in operand order. Reject an incompatible late width with E4066.
A typed destination can give primitive arithmetic its floating context when no free operator can supply the requested result.
A type inferred from an enclosing operand is only a hint. It does not rule out a free operator with a different result.
A free operator that can supply that result still needs parameter evidence before it gives a width to an operand.
Constant initializers use the same operand order when checking for a free operator.
Check the block prefix once in the parent probe. Borrow its live scope for each result probe.
Apply the same branch selection to nested conditional results. A conditional inside an argument stays with the ordinary call checker.
Restore each branch's annotations before checking its sibling. Retain only types that predate the parent probe.
If a declaration choice or a result type remains unavailable, stop the proof. Only the ordinary check binds the operator.
For primitive arithmetic on untyped constants, check the range of the whole expression.
For example, `(#run 300) - 200` fits in a byte and `(#run 200) + 100` does not.
Operations that need a width, such as rotations, still take it from their context.
The infix and explicit forms select the same parameters. Both must keep the original operand bindings.
Keep calls in the same file under one owner until the conversion ends. Reuse an enclosing argument inspection.
Changing the result type of a value block must preserve its declarations and the order of its reads and writes.
Each written call runs `#modify` once. Separate operands and later instantiations still own separate effects.
The decision runs on a private copy of the modifier. Keep the checked arm of each `#if` expression on that copy.
Both the block and its nested `#run` need this choice during lowering. Repeating selection can repeat effects or read different bindings.
A nested `#run` reads incoming keys. Ordinary expressions read the current slots. Only a constant can select an arm.
Keep speculative inspections separate. An effect in a modifier gives no proof of its output type.
On a workspace retry, identify a call, procedure value, record application or expansion by its concrete file, node, template and input bindings.
Capture this site before installing the template bindings. The original bindings determine whether the site is concrete.
Unrolled iterations own distinct nodes. Computed elements also need their backing object and index.
Keep the checked block across a wait so completed runs retain their annotations.
A blocked helper also counts as a dependency failure. The wait still owns the block until the helper becomes available.
For a direct procedure or record predicate, keep completed runs with the concrete call and its bound arguments.
Restore only these results while checking the predicate. Restore the template annotations on every exit.
Keep the runs in traversal order. Each pass advances one cursor. Each clause visits only its own runs.
A saved run does not accept a predicate or publish an instance.
After acceptance, keep only the rewritten specialization key in the decision table.
Reserve storage before effects. Probes and inspections cannot publish decisions. Discard failed attempts.
This keeps declarations in value blocks visible to conditions. A bare condition checked later can bind a different name.
Keep completed conditions for the selected argument. Runs in discarded arms remain inactive.
The same operand check selects polymorphic instances and binds callbacks before evaluation.
The interpreter consumes those bindings. A second walk by name can repeat effects or visit a discarded call.
An inferable bracket literal still supplies its own type.
Check the operand before execution so a rejected result cannot change a `#no_reset` global.
Apply this rule to typed module constants and generic record value arguments, including defaults.
If inference needs a record argument, evaluate the argument even if an earlier type query only inspected its operand.
An active probe can read a saved result. It cannot evaluate a new argument.
Resolve the declared type once. Use it as the operand context and check assignment before the interpreter converts the result.
Once a typed module constant publishes its explicit `#run` result, its operand check is complete.
Do not reopen its value block in the declaration validation pass.
That pass lacks the active checker that identifies the block's local bindings as concrete. It can replay a call's modifier.
An explicit `#run` in an `any` constant uses the same operand check as any other typed module constant.
If resolution of a compound literal type reports an error, stop evaluating the constant.
Leave cycles and pending dependencies to the declaration checker so it can retry them.
Use the type from the checker. The interpreter can store a value in a different representation.
An operator gives each operand a hint until overload selection. Keep the operand type so the operator can apply its own widening rule.
For an `any` destination, keep the concrete result type until ordinary boxing records its type and data.

```
crc_table_make :: proc() -> [256]u32 {
	table: [256]u32
	for i in 0..<256 {
		c := u32(i)
		for _ in 0..<8 do c = (c >> 1) ~ (0xEDB88320 & -(c & 1))
		table[i] = c
	}
	return table
}

CRC_TABLE :: #run crc_table_make() // 1 KiB of constant data
```

- **Any procedure** can run: with loops, pointers, records, arenas and the base library. The restrictions are on its inputs ("Determinism", below), not on its code.
- **The value** is any type with no pointer, or a slice or a pointer to memory that the run allocated: the compiler copies that memory into the read-only data of the program.
- **Typed names.** For `A: T: R`, resolve the named constant before linking its storage. Require the exact type `T`.
  A literal can own static storage without a folded value. A `#run` result can contain relocations.
  Keep the original owner in both cases. An integer copy loses the target of a relocation.
  Leave conversions to the ordinary initializer checks and keep the declaration busy during lookup.
- **Bit fields.** A named `#run` result already holds the bits in storage order. Keep both words of a 128-bit result in read-only data. A field selection and a local copy must read the same bits, even across bit 64. Smaller results fit in a register.
- **The order.** A `#run` needs the typecheck of the procedures that it calls, and their IR. The compiler typechecks and lowers them first, on demand ([../infrastructure/compiler_architecture.md](../infrastructure/compiler_architecture.md), "Typecheck").
- **Constant dependencies.** The checker tracks the whole value and the selected fields or elements of a constant as separate requests.
A read cycles when it needs an active request. A read of a different field or element can finish independently.
In interpreted IR, a read of an inactive aggregate uses its normal initialization order.
If the aggregate is active, a projection requests the selected initializer only when execution reaches the read.
The checker folds the initializer in its declared type. The same request supplies integer, float and aggregate readers.
Use the indices computed by the running procedure. Do not retry the procedure after this read.
Taking an address still requires the aggregate. If materialization fails, stop the run without reading or folding the initializer again.
Check the first direct call reached by a constant initializer before it runs. If its body needs another constant, resolve that constant on the same declaration stack and retry the check.
Select the call by executing the operand in order. The interpreter cannot request a body through an untaken branch.
Checking an ordinary conditional can still instantiate a procedure in either arm. Its standalone runs belong to checking.
An inactive `#if` arm requires no checking.
Only a prefix without effects can restart. Checking a body that executes another run also ends this prefix.
An ordered initializer can require a projection after an effect. Save the [run state](../infrastructure/state_machines.md#5-a-run-of-the-interpreter) until that projection can continue.
A nested run at the execution limit fails without publishing a value.

The interpreter only lowers a procedure after its body check succeeds. A later `#run` that calls a procedure with a failed body check stops at the same failure.
An unfinished or invalid dependency blocks the run. Its checker owns the diagnostic, including a cycle that it reports later.
If execution fails without a diagnostic or a blocked dependency, report the failure at that `#run`.
Errors in other declarations do not suppress this diagnostic.

### Retained storage (`#no_reset`)

Each `#run` is an independent evaluation. On first use, it loads an allocation from the latest published state.
All pointers and slices into that allocation share the same private bytes.
A nested evaluation or suspension preserves the parent's private bytes and addresses.
A later first use of a different allocation can see a newer publication.
A nested `#run` cannot see unpublished writes from its parent.

On success, publish the bytes that the evaluation explicitly wrote. Take all other bytes from the latest accepted publication.
Reads do not claim writes. A write of the existing value still counts, as does a parent write made before a nested `#run`.
This orders conflicting writes by publication, keeps existing reads stable, and lets a suspended run continue without replay.
Track writes by allocation and byte range, including writes within a relocated address.
Validate the composed value with the same typed walk as a value from a single run.
An evaluation that fails publishes no writes of its own.

`compiler.output_write` consumes the byte range visible to the active evaluation at the call.
Read that range after checking its live allocation. Do not follow a relocation to previously published storage.
Write the bytes synchronously or copy the range before it leaves the call. Later writes cannot change an earlier output.
This operation does not publish retained storage or change what a nested evaluation can see.

### `#insert`: generate code

`#insert` takes a compile-time string or a `Code` value and puts its declarations or statements at its place.

```
Fields :: string.["x", "y", "z", "w"]

Vector4 :: struct {
	#insert #run fields_text(Fields, "f32") // "x: f32, y: f32, z: f32, w: f32,"
}

swap_all :: proc(a, b: ^Vector4) {
	#insert #run for_each_field(Fields, #code { a.$F, b.$F = b.$F, a.$F })
}
```

- **`#code { ... }`** gives a `Code` value: the parsed tree of the block, before the typecheck. A procedure takes it apart and builds a new one with the procedures of the source module `compiler`.

### Inserting code in a procedure

`#insert(expression)` ends at its closing parenthesis. Surrounding operators
and call arguments belong to the containing expression. An unparenthesized
operand extends to the end of its expression.

A `Code` parameter of an `#expand` procedure holds a compile-time value.
Resolve it once per expansion and bind it as a constant, without a runtime
argument slot. Each insertion checks a separate copy of the fragment.
Each copy runs when control reaches it. Quoting does not run the fragment
or bind its names.

Resolve the inserted names in the lexical scope and file of the insert.
Keep an expansion hygienic. To select a caller binding, put a selector on an
explicit `Scope` parameter in the fragment. Report errors at the quoted
source, even if it is in another file. Iterator bodies are different: they
bind in the caller's scope with the iterator's value and index aliases.

An insertion can supply the target of an assignment. The enclosing assignment
owns the write. Follow the saved file and node through each insertion to find
the binding. Apply the same restrictions to a parameter, a read-only binding,
a named type, a procedure and a variable outside a parallel loop.
The generator is an input. Inspect its names as reads and never run it again
to recover the target. An inserted expression still needs a value: the discard
placeholder belongs to the assignment list.

- **A string** is parsed at its place, as if it was written there. The compiler writes it to a generated file, and a fault in it names a line of that file ("The place of generated code", below).
- **No macro of the text of the source.** `#insert` works on whole declarations, statements and fields, never on a part of a token.

### The build program and its messages

The build program is the `#run` of a procedure that creates a workspace, gives its options and inputs, and reads its messages.

An incremental build program can change a declaration before the compiler checks it.

```formula
#module build

#import "base:compiler"

#run build()

build :: proc() {
	workspace := compiler.workspace_create({mode = .Modify})
	assert(compiler.workspace_begin(workspace, "program.fm"))

	for {
		message := compiler.message_next(workspace)
		switch message.kind {
		case .Parsed:
			declaration := message.declaration
			if declaration.name == "BUILD_LABEL" {
				assert(compiler.declaration_replace(declaration, "BUILD_LABEL :: \"instrumented\""))
			}
		case .Complete:
			assert(message.result.ok)
			return
		case .Typechecked, .Phase, .Output:
		}
	}
}
```

## Workspace data in a build program

`global_place` reports a location only for a module global retained in the output. A declaration alone does not reserve storage. Otherwise a discarded runtime global such as `linux_slots` can create a spurious module import. Two procedures can use the same local name. A lookup by name cannot identify their static storage.

The checker gives `@(static)` and `@(thread_local)` locals global storage symbols. These symbols keep the local name and declaration node for their lexical identity. Only the body checker checks that declaration. An early `#run` or a body retry can create storage before the next module pass or declaration wave. Module passes skip this storage. Neither workspace mode gives it a declaration message or a modification window.

The public snapshot carries deterministic type sizes, alignment, procedure
ownership, source spans and resolved imports. A type without a finished layout
does not force layout during a parsed message. Native profiling and inspection
use the same symbol indices; timing never changes a build result.

The same build program can check several roots. Creation takes optional settings for the system, mode and collections.
An explicit workspace system takes precedence. Otherwise, each child inherits the parent target.
Apply the same rule to a workspace created directly for inspection or typing replay.
The loader, `target.OS` and `#config(TARGET_OS, ...)` must agree before the first import.
Keep the short call for the default configuration. A check or compilation returns a Build_Result. Its ok flag reports
success. Diagnostics survive failure. A build program reads typed records, never the rendering for a terminal or JSON.
Keep the diagnostic severity, rule, source span and related notes, including the distinction between deletion and no edit.

Each message carries its own payload. A later call cannot change the previous message. The final message carries the
result. An edit still requires the declaration of the current wave. A reference identifies the workspace and the run;
reusing a workspace must not silently redirect an old reference. A type in the child is not a typeid of the parent.
Copy only the public data into the build program. Keep type fields and output bytes available on demand. A result must
not borrow strings from a cleared child arena. Use the existing constant object and interpreter machinery for records.
When a constant object stores a string or cstring, copy its backing bytes and a trailing NUL into the receiving program.
The interpreter can keep those bytes as a lookup key after the child exits. For a file already owned by the receiving
program, reuse its terminated storage and keep the view offset in the relocation.

```formula
#module build

#import "base:compiler"
#import "std:binary/elf"

#run build()

build :: proc() {
	workspace := compiler.workspace_create()
	result := compiler.workspace_compile(workspace, "program.fm")
	assert(result.ok)
	assert(elf.write(workspace, "main", "app"))
}
```

Use `workspace_check` if the build program needs declarations and diagnostics without machine code. Iterate over
`result.declarations` to read each declaration. Use `compiler.fields(declaration.type)` to inspect a checked
struct's fields. Output metadata is in `result.output`, `result.procedures`, and `result.foreign_imports`.
Binary writers can still read image bytes and relocations from the workspace.

A direct `workspace_compile` that emits an image inherits the parent's body check policy in Add mode.
With the build policy, the checker still checks exports and follows dependencies from its roots.
An unused dependency body can remain unchecked. Its declaration and source body remain available for inspection.
Use `workspace_check` to find errors in unused concrete bodies. Modification mode, message waves, and native
inspection with a full-check parent keep the full body check.

## The messages

This table describes the messages planned for the multi-output API. See [The state of the compiler](#the-state-of-the-compiler) for the current payloads.

| Message | When | What the build program reads |
|---|---|---|
| `File` | A file of an input is read | Its name, its hash, its count of lines |
| `Parsed` | A wave of declarations is parsed, in the modification mode only | Each declaration and its `Code` tree, before its typecheck |
| `Typechecked` | A wave of declarations has its types | Each declaration: its name, its source module, its kind, its type, its attributes and notes, its `Code` tree with the types |
| `Generated` | A wave of procedures has its machine code | Each procedure: its size, its count of instructions, its stack frame. Read only |
| `Phase` | A phase ends for the whole workspace | `Parsed_All`, `Typechecked_All`, `Generated_All`, `Written` |
| `Output` | The code of one output is placed | Its name, its segments with their bytes, the symbols, the relocations, the line rows, the types and the variables for the debug information |
| `Error` | A diagnostic | Its place and its text. The build program can count it, not hide it |
| `Complete` | The end | The counts and the time of each phase, for the measures |

- **What the build program can add.** Text or `Code` with `text_add` and `code_add`, before the phase `Generated_All`. A new source module or file with `source_module_add`. In the modification mode, the changes of "The modification mode".
- **What it cannot do in the addition mode** (the default). Change or remove a declaration that exists, or change the body of a procedure. The modification mode allows some changes, in two windows ("The modification mode", below).
- **The filter.** `intercept` names the kinds of messages. A kind that is not named costs nothing: the compiler does not build the message and does not wait.

## The phases and the waves

The compiler works in parallel, so the order in which declarations finish their typecheck changes from one compile to the next. The messages must not show that order. So the compiler delivers them in waves:

1. **A wave** contains the declarations ready for delivery. Collect their indices in file order and in registration order within a file.
2. **The build program reads the wave** one declaration at a time. A queued addition cannot change that list.
3. **`Typechecked_All`** returns control to the build program when no more declarations are ready. All additions pending at this boundary start one more round. The calls run within the interpreter's step budget. A fixed round count rejects finite generators and makes their outcome depend on internal retries in modification mode. Before `workspace_begin`, additions join the initial source. During checking, queue them until the next `Typechecked_All` boundary. From `Generated_All` onward, `code_add` returns false.
4. **Declaration preparation closes [the context](context.md)** before directives execute. In modification mode this follows `Parsed_All`. Fields and default declarations added before `workspace_begin` participate. A later `#insert`, a branch selected by `#run` or a later wave cannot add either. Only the value of an existing default can wait.
   If a field type prevents publication, a started workspace returns `Complete` with the original error. It sends no typechecked declarations or output.

An accepted addition belongs to the build. If the scanner or parser rejects it, finish with the original diagnostic.
The offset in `<code_add>` refers to the pending text, including the newline between additions in the same round.
A rejected replacement stays local to the edit. A storage error ends the build in both cases.
Report the source of the diagnostic even when the error prevented the creation of a file or a syntax tree.

File-level `#if` and `#insert` can be the only declarations in an addition. They have no symbol to mark as waiting.
Visit them even when the symbol count stays fixed. Only the selected branch participates.
Keep an unresolved directive open until an addition or a closed modification wave can supply its input.
Record a branch choice or generated file once. A retry must skip completed work, including its `#run`.
When a directive needs a builtin alias to close a wave, track the binding as long as a directive can shadow it.
A generated `#if` can hide diagnostics and still retain the alias, even if another operand suspends the condition.
If a later declaration shadows that builtin, report the cycle at the alias. Replaying the generator can repeat effects.
Exclude reads inside `compiles(...)`: the probe restores the symbols it changed.
A declaration can need the same value more than once, during folding, validation and a later workspace wave.
Keep the original result and type before conversion. If a scalar fold needs a different kind, reject that fold without running the expression again.
Publish the type that the numeric fold produces for an inferred constant. An untyped operand takes the type of its typed peer.
Carry floating-point types with the operands, including across suspension. Do not execute a run to discover its type.
Keep a completed `#run` on its expression node. Separate calls and specializations must keep separate effects.
Keep a terminal interpreter failure and its diagnostic for the same concrete call. A retry reads the failure without executing the call again.
Probes, suspended requests and provisional checker diagnostics do not publish a terminal failure.
Use one concrete site for a saved failure and for a suspended execution. Its syntax identifies a fixed binding or a specialization.
A computed array also identifies the site by its backing object and current element. The index of a runtime loop still cannot cross into `#run`.
Keep the backing object and cursor across checks of a concrete local initializer, even when no dependency suspended it.
Otherwise a second check can change the value while a dependent run still holds its first result.
Local type aliases and constants belong to their block. Template bindings require separate concrete syntax before a site can retain results.
Local aggregate storage has no module declaration. Reporting it to a workspace creates another modification wave on every retry.
The interpreter also matches the owning request and the entry procedure before it resumes.
An array dimension needed by `len` is a real dependency, even when the operand is a literal or a projection.
Resolve that dimension in the normal checker so the result and its retained effects become visible together.
Do not use a speculative value check to find a fixed length. Read the operand's layout without evaluating its elements or index.
An omitted argument of a call inside a fixed-length operand cannot stop the enclosing expression.
Completion and write diagnostics must apply this rule before checking a later operand or assignment.
If a worker cannot inspect the layout, retry on the coordinator before choosing a value check.
Apply the same rule to module and local constants. Check the operand's types, including its index, even when its value is unused.
Discard the annotations of a type inquiry before checking a view for its value. Keep completed runs that determined its type.
A view can still need its bounds or backing value.
For a projected `cstring`, read the selected pointer and count bytes up to the first zero.
Its enclosing array gives no information about that count. Keep the index and its effects in the value dependency.
A conversion to `cstring` as the operand of `len` uses the same checked value as a named constant of that conversion.
Use the existing view or address relocation. Read only the available storage from that offset, and require a terminator there.
Keep a completed bound or index when a constant read resumes. A failed check must not fall through to another value read.
Only a pointer value permits implicit dereference for `len`. A pointer type does not name an array or a vector.
Use the same container type for layout and value checks of an index through a pointer.
For one-argument `min` and `max`, recognize a type operand before resolving it. A recognized type can require a dimension before it yields a numeric type.
In a procedure, a scalar fold can finish a `#run` before the checker knows the rest of a condition.
Use that result when checking the operand and when resuming the body. Bind local constants again from the saved result.
Only reuse nodes with fixed bindings. A shared template or computed element can change value between evaluations.
When a comparison needs a `#run` operand, its checker selects the common type before the folder asks for either value.
Inspect the peer's type before asking for its value. If that type is available, execute the comparison operands in written order.
The type inquiry uses the expression probe. Only an existing type or a request for a required input can leave it.
Restore locals, declaration changes, diagnostics and overload bindings before checking either operand for its value.
A local constant in the probe can supply its type without its value. A standalone run still belongs to the ordinary check.
When a required run reads a conditional value, first resolve the deferred inputs of its condition.
Fold a checked comparison in that condition from left to right. Type checking can still require earlier inputs.
Inspect the inactive operand for its type only. Its deferred local values are not inputs to the run.
An ordinary `if` in a required run still checks every clause. A known condition excludes only the execution of the inactive arm.
Do not request a typed local constant's value for an ordinary reference in that arm.
Keep value reads needed for checking, such as a dimension or an input to a nested `#run`.
Use the checked conditional choice in lowering. Do not lower an arm whose deferred values were never requested.
The same branch rules apply when the inquiry checks an omitted default or the body of a local procedure it reaches.
If the interpreter must evaluate the condition, prepare both arms before executing the procedure.
Keep the branch choice in the checked body. Recompute it when a later check uses different bindings.
During replay, keep an unrelated constant's pending condition with its declaration.
The condition can contain the first run in the block, even when the initializer itself is an ordinary constant expression.
The constant must still shadow outer names, but it cannot prevent a later input from selecting the block's type.
If the initializer has no type yet, keep its dependency on the binding. A direct or captured read can still require it.
When a required input calls a procedure, inspect the omitted defaults of the selected signature in their declaration scope.
Use the checker's reads to request deferred initializers. An explicit argument or a rejected signature supplies no default dependency.
An inspection can validate the type of a nested default without preparing its value.
Keep validated concrete field indices in a set local to that inspection.
Record only fields whose validation unblocks a parent. Release the set when the inspection ends.
Use the probe journal only to restore the previous state.
When the requested run executes, activate its omitted arguments through the normal default check.
Identify a request by the outer call, the path of omitted arguments and the run in the last argument.
Each step records the call site and the parameter in its source. Clones share their source tokens.
For inserted text, compare the text and the chain of insert sites back to the source tokens.
A replay can parse the same text again. Its generated token table does not identify the parameter.
Clones keep their template's insert sites. The source arena keeps those sites alive after the probe drops their file slots.
When replay keeps a generated file, keep its association with the insert site.
The next check can then find the completed run in the same concrete default.
Journal checks of reused generated expressions so a probe cannot leave provisional bindings in the fragment.
Two specializations of an enclosing procedure can give an inner literal the same name.
An anonymous signature has no name. File numbers, type indices and binding order can change during replay.
Keep the path only until the inquiry resolves that input.
Keep the result on the concrete instance selected by ordinary specialization.
When a conditional default needs a deferred value, settle its condition before requesting either arm.
Keep a checked default's condition result with that concrete default across replay.
Keep a procedure literal's declaration when replay retains its concrete default.
Use the selected signature to identify a concrete default. Its parameter position can still name the polymorphic template.
Restore the other expression annotations. Reuse the literal's symbol at the same file and node on the next check.
Separate literal sites and separate specialization files keep their own declarations.
A type query that obtains its result from layout alone discards reads of omitted argument values.
Resolve a required key or branch condition in its original scope. A block can introduce that scope inside an operand.
Replay the declarations before resolving the input. Export the scalar key or branch choice and repeat the inquiry.
If the probe cannot obtain the type, check the operands normally. Only that check reports operand errors.
The selected free operator supplies contextual operand types. A symmetric match swaps parameter positions, not the order of effects.
A call inside `#run` can still have an untyped result. Use the resolved call's type, including through aliases and selected branches.
For example, an `f32` parameter makes `#run(min(1 / 2, 1))` equal to 0.5. A typed argument or an ordinary procedure keeps its own arithmetic.
When a modifier determines the result of a run's call, a speculative inquiry can lack the peer type.
Check the call to obtain its signature before executing the run. Keep the contextual operand pending until operator selection.
Keep an operand's explicit type during inspection, including the width of rotations and the type of divisions.
A type dependency can require a key or a compile-time branch before the checker can select the operand type.
Keep those results at their original sites. A value check must not repeat a run or a modifier from selection.
When an ordered type inquiry accepts a direct call, the value check reuses the site's accepted predicate.
Match the original bindings for the modifier and the rewritten bindings for the predicate.
An unfinished or refused decision cannot supply acceptance. The procedure instance alone does not identify a call site.
Resolve a direct operand's compile-time branch in the initializer's scope before probing a possible free operator.
Otherwise the temporary checker can execute a modifier and discard its signature. An unrelated overload then doubles the effect.
This rule does not change the ordinary constant arithmetic folder or when an inspection requests a procedure body.
Primitive scalar arithmetic in a module constant folds the right operand first.
Every selected free operator calls a procedure. Its use in a module or local constant needs an enclosing `#run`.
This rule applies to unused constants and to operators inside conversions, aggregate elements, and conditional values.
A run on an operand does not permit the surrounding operator call.
Within an enclosing run, operator binding checks and executes the written operands in source order.
The initializer check uses ordinary operator selection before the folder asks for values.
A declared aggregate type settles a type inquiry, but an initializer inquiry must still inspect its elements.
The token table rules out operators with no declarations. Only a selected declaration proves that a call needs `#run`.
A type probe does not execute the operands of a rejected call. Its temporary bindings do not reach the folder.
Only check the selected branch of a compile-time conditional. Keep any result needed to select that branch at its original site.
An inactive logical or conditional operand in a constant can supply a type. It cannot start a run.
This rule also applies when a directive checks an operand before folding a comparison or interpreting its condition.
Use the ordinary branch type check for names, operand types and keys needed by those types.
Do not materialize an inactive computed array or read its subscript for its value.
Read the type of a named constant in the inactive operand without requesting its value.
Keep the selected operand's evaluation order and completed runs when the directive later reads its value.
The enclosing logical operation still decides which comparisons need a value. A skipped comparison starts no execution.
If inspection of a `#run` operand reports an error, stop checking that operand.
Trying another representation can repeat both the run and its diagnostic. Keep independent errors from the other operand.
Argument inference and overload selection can visit an argument several times.
A procedure call supplies its result type before the surrounding call chooses an overload.
The outer call keeps a list of the procedure calls checked inside its arguments, including calls inside conversions and operators.
A candidate reads their results. Rechecking the entire tree at each level makes the cost exponential in the nesting depth.
An intrinsic can select the operand type after inspecting its arguments. Keep operands that already have that type.
When a block needs conversion, convert its result in the same argument scope.
Repeating the statements allocates new locals while cached calls still read the original local slots, including procedure aliases.
Only an unbound direct name selects the special form of `compiles` or `is_constant`.
A visible declaration or alias owns its call, including argument checks, effects and reachability.
Use the checked call binding after lexical scope ends. A probe binds its boolean result, while a procedure keeps its call target.
Neither special form supplies a value for an alias.

Keep the bound boolean of a completed `compiles` or `is_constant` call in that same argument scope.
The operand belongs to the probe. Replaying its inputs in the caller can introduce reads, captures or effects.
Clear those marks on every exit. A later workspace wave can change the bindings. Untyped literals still take the selected parameter type.
A generic overload probe borrows the operand. Restore its annotations on exit, including completed runs and links to expanded calls.
The probe can read a completed `#run` argument when a parameter requires a constant. It cannot evaluate a new `#run`.
The numeric checker can fold an untyped run operand privately to check a candidate's range.
This fold does not provide a value for an unevaluated run in an `is_constant` operand.
Build the selected instance outside the probe. A trial cannot publish a `#run` effect or leave the instance in the cache.
For a call or a procedure value, match the final signature after `#modify` and `where`. Only the winner owns defaults and a body.
If a known argument cannot match a fixed parameter, reject the direct call or candidate before its `#modify` and `where` clauses.
If `#modify` can change the binding, the parameter type stays unknown until the modifier runs.
Distinguish a rejected signature from a decision that needs a fresh `#run` or a change to the host.
An ordinary probe can inspect the input type. It cannot run the input, change a workspace or write a file.
If the first remaining member needs a decision, the caller evaluates its constraints in isolation.
Earlier requests for incompatible argument widths still require an explicit type. A decision cannot choose a width for another member.
Check the rewritten signature before the decision takes effect. Keep the rewritten bindings for the selected call.
Do not run the modifier again to publish its instance. A false predicate or a mismatched signature discards the decision.
An accepted constraint keeps its procedure instances, expansions and completed defaults. A signature trial cannot publish a default.
Keep the old fields until the outermost decision and its host accept the candidate.
Restore them in reverse order on rejection. A contextual dependency still owns the changes that it lent to the probe.
An expansion has no shared procedure instance. A wait in its caller can repeat the selection.
Keep an accepted predicate with its site, member and rewritten bindings. Publish it only after the signature and the host accept.
Use separate keys for the modifier and its predicates, including element zero of a computed array.
Keep the decision kind the same width as the other fields. A map key with padding needs field iteration during bootstrap.
Separate calls evaluate their predicates independently. A rejected candidate leaves no predicate for a retry.
Keep a denial separate from an evaluation failure. An explicit `false` permits the next candidate.
A failed load, arithmetic fault or invalid modifier stops selection. Report the fault at its source before discarding the trial.
An unresolved dependency still suspends the check. A question that cannot start a run has no decision to report.
A known argument key permits a decision. It does not imply that the decision has all its inputs.
A helper can read a module constant whose initializer needs execution. Only the enclosing constant walk can settle that declaration.
Pass the dependency out of the private decision. Discard its provisional effects and retry the same candidate after the initializer finishes.
If the caller has already executed an effect, settle the dependency synchronously and retry only the decision.
Never restart the caller to repeat a published effect.
A missing value cannot select a later member. Explicit questions have no authority to request this execution.
An initializer that already reported an error has no value, even when its evaluation is complete.
Stop selection at that read and propagate the failure without another diagnostic.
Only a predicate that evaluates to false or a modifier that refuses its input permits the next matching member.
Only the accepted signature publishes the effects of its constraint.
The question owns that missing binding across changes of lexical scope. A specialization can temporarily clear the active body.
An inner question restores the outer answer on exit.
The signature trial outside the constraint remains speculative. Its errors cannot escape into the caller.
Keep publications to retained globals and their shared storage in the decision until it accepts.
Use the decision's current state for first use and publication. A later run in the same decision can see earlier publications there.
A refused decision publishes nothing to its enclosing scope.
A constraint can select another group. During inspection, pass the need for execution to the enclosing constraint.
During its decision, let the child see the current globals and start a new segment of the same undo log.
If the child fails, restore only its segment. If it succeeds, the parent still owns every change and pending output.
Only the outermost accepted decision can send output to the host. An explicit expression probe suspends this permission.
Keep the result of a pure modifier with its selected signature too. Checking it again while binding the winner doubles
the work at each level of a chain of groups, even with one member per group.
If the interpreter cannot reserve storage for execution or a retained snapshot, stop the decision.
Keep the first storage diagnostic on the constraint host. Report it at the caller after the probe releases its clone.
Within one program, nested decisions share the outer call site. A child workspace owns its own file indices.
Only a complete snapshot can replace published roots or shared objects. Unsupported operations and ordinary refusals keep their own outcomes.
A direct call owns one decision across its modifier and predicates, including any accepted child groups.
Use the same provisional declaration scope as a group decision. The outer call alone owns a persistent decision key.
Keep child instances visible within that scope. Defer their notes with the concrete bindings until acceptance.
The deferred note owns its compile-time parameter mask in the program arena.
Argument inference and expansion release their scratch storage before the enclosing decision completes.
Run only the notes of the marked parameters when the decision accepts.
On a wait or refusal, remove only declarations created in the scope. Discard their run results with their effects.
Otherwise a retry can reuse a child without its writes, or interpret cached code for a reused symbol number.
An accepted constraint owns the entire declaration prefix at the end of its evaluation.
Take that checkpoint before the trial signature adds its temporary procedure.
A helper with no local variables can still declare a nested procedure. Its checked calls refer to that symbol by index.
Keep the body and its declarations together, including after a child decision. Restore both on refusal or suspension.
In modification mode a note on a new instance can wait for its helper's wave even with a literal predicate.
Resume the note with the instance bindings before the body. Only a completed note counts as evaluated.
A refusal discards retained writes, new workspaces and queued output. Report an execution fault at its source.
Constraint_Host sends files in order after the outer decision accepts. On the first write failure, report E7039 and skip the remaining files.
Discard provisional compiler effects. The compiler cannot undo earlier writes. The writer determines the state of the failed file.
A direct constraint can change only workspaces it creates, as for a group decision.
Keep `compiles` and `is_constant` inside their own probes, even if a modifier asks the question.
The answer to a probe that needs an unresolved constraint is false. It cannot start a second selection with effects.
Do not skip the undecided member inside a probe. Its result type can differ from every later member.
An ordinary `if` in the modifier tests a condition when the modifier runs. Checking both arms precedes that test.
Use `#if` to discard an arm before the checker reaches a `#run` in it.
An expansion follows the same rule as a procedure call. The candidate reads the result type without entering its body again.
An expansion owns a copy of its body. Each unrolled iteration has its own nodes.
Reuse results in the same copy. Separate calls and iterations must still evaluate their own expressions.
A record layout can run a procedure before the global declaration pass. Resolve the type of a referenced global on demand.
The same layout can take a procedure as a value before the signature pass. A direct call, a value and a local alias
request the same declared signature, including its ABI. Never store an unresolved signature in a local binding.
An unevaluated operand yields to the declaration type stack. A running initializer can start a nested signature check.
Only the call needs the body. Taking a procedure as a value cannot execute its defaults or publish its body.
When additions stop, resolve outstanding directives with the same diagnostics as a direct build.

A mutable global needs its initializer. A procedure needs both its parameter defaults and its body.
Track these waits separately. Finishing one check cannot publish a declaration that still needs another.
Retry only unresolved values after new declarations or a modification wave. Keep completed `#run` results across retries.
For a generic procedure, check a default with the type and value arguments of that instance.
The default of a local procedure can also name constants captured where the procedure was declared.
Keep completed defaults when a compile-time call checks an instance before the general pass over declarations.
An omitted argument requests its default during call checking. The request uses the concrete signature and the declaring scope.
Lowering reads the checked expression. A second check during lowering can suppress its errors or repeat a compile-time effect.
When additions stop, check outstanding values with waiting disabled. Report the error at the original expression before generation.

The cost of a barrier is the wait of the threads for the slowest unit of the wave. The compiler makes a wave at the end of each phase, and inside a phase only when the build program intercepts the messages of that step.

## The place of generated code

A `Code` value carries the origin of its tokens. Generated text has its own syntax tree.
Keep the originating file, module and insertion site so lookup and diagnostics use the right scope.
A repeated check can reuse a fragment only when both the text and the source location match.
Two insertions with the same spelling can see different declarations.

A scanner or parser error in a batch of additions identifies `<code_add>`.
The source span refers to the whole batch, including separators between calls.
A rejected replacement leaves the original declaration available to the build program.

## Host effects during signature selection

Guard the host call itself. A helper can hide a workspace edit or an output from the signature checker.
A probe without a decision stops before the effect. Resource and metadata reads keep their usual dependencies.

A decision owns the suffix of the workspace table that it creates. Existing workspaces stay read-only.
Declaration handles carry their own workspace number. Even a stale handle must leave the previous refusal intact.
On rejection, destroy the suffix with its child programs. On acceptance, keep the handles in place.

Copy output names and bytes at the call. A child program can reset its arena before the decision ends.
An inner acceptance appends to the enclosing queue. Only the outer acceptance calls the writer, in order.
Report a writer failure at the stable decision site. Earlier successful writes cannot be undone.

## The modification mode

The build program has two modes, which `Workspace_Options.mode` selects:

| Mode | Option | What the build program can do |
|---|---|---|
| Addition | `.Add` (the default) | Add source text to the root module |
| Modification | `.Modify` | Add text and edit the declaration in the current message |

The modification mode exists for instrumentation and for rewrites over a whole program: count the calls of each procedure, add a check at the entry of each export, replace a procedure body with a generated one. Jai allows the same.

### What changes, and when

An edit must name the declaration in the current message. A later message closes the previous edit window.
On refusal, `modification_refusal` explains which condition failed.

| Window | Message | What the build program can modify |
|---|---|---|
| Before typechecking | `Parsed` in modification mode | Remove or replace the declaration, or replace its procedure body |
| After typechecking | `Typechecked` in modification mode | Replace a procedure body while preserving its signature |

- **The procedures:** `declaration_replace(declaration, source)` and `declaration_remove(declaration)` in the `Parsed` window; `body_replace(declaration, source)` in both windows. `declaration_body_source(declaration)` reads the current body.
- **Reading a note count must not advance the workspace.** At `Parsed`, the caller can still replace the declaration.
  Count the attached note expressions without evaluating their values. Exclude the `identity` marker and compiler attributes.
  Only the workspace that checks the declaration can execute its notes and report invalid values.
- **A new body is typechecked again**, against the type that the declaration keeps. A fault in it names its place by the rule of "The place of generated code".
  A template edit also replaces the body of each live specialization. Checked calls already name its symbol.
  Keep that symbol, its signature, notes and operator scope. Save the concrete bindings before entering the original body.
  A retry must see the parameters without inheriting constants from the discarded body.
  Give each specialization its own syntax and check it again, including its context calls and closure transfers.
  A specialization with its own `Typechecked` message accepts a body edit in that window, even if nobody edited the template.
  Read the header from the current declaration in the cloned syntax. Its source can contain other declarations before the template.
  An edit of one specialization leaves the template and its other specializations unchanged.
  Leave unrelated bodies and their compile-time effects alone. A later call with the same arguments reuses the updated symbol.
  A local template belongs to the discarded body. Retire its concrete instances and the literals in each copy before the next retry.
  Otherwise a later addition can resume a discarded `#run` or report a diagnostic from an obsolete body.
  The cache records a procedure before checking its defaults and body. Visit it in that order to reach nested instances in one pass.
  Follow ownership only. An ordinary call can refer to an instance shared with surviving callers.
- **Two modifications of one declaration in one wave** apply in the order of the calls. The build program runs on one thread, so that order is fixed.

### Why the windows are fixed

A modification is deterministic only if no other unit used the old form before it. The parallel typecheck does not give that guarantee alone:

- **The type of a declaration** is read by each user as soon as it is ready. So the type changes only before the typecheck of the declaration starts: the window `Parsed`, with the typecheck of the wave waiting for the build program.
- **The body of a procedure.** In modification mode, `#run` waits for the `Typechecked` wave of a modifiable declaration to close.
  A procedure literal belongs to its enclosing expression. It has no separate declaration message or modification window.
  The procedure list of the image still includes the literal. Inlining and context analysis start after `Typechecked_All`.
- **A later window is refused.** At a later wave, a `#run` can have executed the old body or not, depending on the schedule. A modification there makes the output depend on the schedule.

### How a reader sees a modification

An accepted edit needs the complete replacement text and both BLAKE3 hashes, including the hash of empty text after removal.
A window or syntax refusal leaves the workspace usable. A storage failure ends it with E5004.
Publishing a partial record or a shortened procedure name makes the build result disagree with the source or the image.

- **The build record** holds one entry for each modification: the declaration (source module, file, offset, name), the window, the kind (replace, remove, body, attributes), the BLAKE3 hash of the canonical encoding of its `Code` tree before and after, and the place of the call in the build program. A recipe of modus keeps the build record with the outputs.
- **The code that runs has a place.** A body built from a `Code` value points to the source of the build program; a body built from a string points to its generated file ("The place of generated code"). So a debugger shows the code that runs, not the replaced body.
- **The log** has one line for each modified declaration, with its name and the place of the call.

### The cost

- **The addition mode pays nothing** for this mode.
- **The modification mode** adds one barrier for each wave of `Parsed` messages, and `#run` waits for the close of the `Typechecked` wave of each procedure that it executes. The time of each wait is in the message `Complete`.

### The test that breaks it

A workspace in the modification mode holds `f :: proc() -> int { return 1 }` and `K :: #run f()`. The build program replaces the body of `f` with `return 2` in its `Typechecked` wave, and records a second replacement of `f` at `Typechecked_All`. Compile it with 1 thread, 16 threads, and `--schedule-seed=N` for 100 seeds. Each compile must give `K = 2`, refuse the second replacement with the same text, and write the same build record, log and outputs.

## Determinism and `--impure`

Pure `#run` is the default. What pure compile-time code can read:

- **The files of the inputs.** The build program names each input with `input_file` or `input_folder`. The compiler records the path and the BLAKE3 hash of each file it reads. A recipe of modus gives the inputs by hash, so the record of the compile names exactly what it read. `#load("name")` reads a path from the folder of its file, `..` allowed, as in Odin (decided by the owner on 2026-12-02, so the translated code of modus reads its resources unchanged); its value is a constant string, and a variable with no type that it starts has the type `[]u8`, as in Odin (`kernel_file := #load(...)` of the boot program of modus); the record of each file that it reads, with its hash, comes with the cache of modules.
- **The options, the source and the messages.**
- **Its own memory.** Each run has an arena of the interpreter. A pointer of compile-time code is an offset in that memory: it never shows an address of the host.
  A folded pointer argument can also carry an explicit number for a conversion. Keep its target bits only outside the reserved ranges for frames, data, the allocator and procedures.
  A number in those ranges can alias an unrelated allocation or procedure. Require a relocation there, even before the run allocates its first frame.
  The target layout fixes the data range. Host page commitment and scratch limits affect allocation only.
  Windows initially commits no pages, so the length of the host buffer cannot define the end of that range.
  Passing a number grants no storage. Loads, stores and pointer results still need their usual checks.

What pure compile-time code cannot read: a clock, the environment, a path of the host that is not an input, the network, a foreign procedure, a raw system call, a random source (a seed in the options gives a generator of the base library), the count of threads, the order of the work. Attempting a foreign call or raw `syscall` without `--impure` stops the compile with a diagnostic stating `--impure` is required.

### Opt-in `--impure` build programs

Passing `--impure` (for example `formula build --impure examples/visualiser`) opts out of the pure sandbox for interactive host tooling such as a live compilation visualiser (`src/commands/build.fm`, "Build-script mode"):

- **Build-script mode belongs to executable builds.** A pure executable build with a top-level `#run` and no `main` runs the build program during checking and writes no executable. An object, IR, or module build continues to its writer after the same check. Checking executes each top-level `#run` once.
- **Native execution replaces checking-time execution for a build script.** `build --impure` requires executable mode, a top-level `#run` in the root module, and no `main`. It cannot build a test runner. `check --impure` checks the source without executing the top-level statements.
- **A script cannot also define a program entry.** If the root has a top-level `#run` and a `main`, both commands reject script mode after checking the target. An inserted `main` follows the same rule. A check without a script can still inspect `compiler.HOST_OS` while checking an ordinary target program.
- **A build program becomes a program of the host.** When the root module has top-level `#run` statements and no `main`, the compiler writes an entry that runs those statements in their order, builds an executable for the host with it, runs that executable, deletes it, and exits with its code. The statements do not run in the interpreter then (`run_top_level_runs_in_list`), so they can call foreign procedures and make system calls.
- **The native entry uses the selected declaration lists.** Walk the root module in file order, including files added by `#insert`. At each declaration `#if`, walk only the selected branch. Copy the parsed operands into private statement fragments for the host checker. Reuse the tokens, names and source bytes. A parsed run block is already a procedure call, so its `return` leaves only that block.
- **The native entry preserves file scope and source locations.** Resolve imports and file-private declarations in the file of the directive or insert site. If the host excludes that file, retain only its source positions and use the root module scope. Report quoted operands at the quotation and generated strings at the insertion site. The same statement fragments feed `check` and `build`. The coordinator checks the entry because a worker retry can clear the fragment bindings.
- **Discovery and native checking use different targets.** Discover the script and its top-level statements in the requested target's root module. Follow only the dependencies of declaration directives until discovery finds `main` or closes the set of declarations. Do not resolve unrelated initializers or signatures during discovery. If discovery finds `main`, finish checking the same program for the requested target. Otherwise check the synthetic entry and the script for the host, also for `check --impure`. Ordinary programs and separate workspace builds still check calls against their own target.
- **Root declaration choices belong to discovery.** In a shared root file, replay each selected declaration branch with its statements. An early architecture comparison and a deferred call that computes the same condition must select the same declarations. Reuse generated text and deferred results at the same site so that their producers run once. The host still selects its own files, checks procedure bodies and evaluates the platform guards of its libraries.
- **A replayed condition still uses its imports.** Transfer the usage marks of matching files. The host can skip the only use of a name when discovery reads it inside a generated condition.
- **Host OS identification.** `compiler.HOST_OS` and `target.OS` share `target.Os` so programs can compare them directly. A pure build always reports `.Unknown` for the host to keep its output independent of the build machine. With `--impure`, the host comes from the running compiler, even when the program targets another OS. Keep `Workspace_System.Default` separate: it inherits the parent target.
- **Modus recipes never pass `--impure`.** Pure reproducible builds remain the uncompromised default.
- **Not built:** a native `#run` in the compiler process (machine code mapped writable, then executable, with the procedures of `base:compiler` bound to the live compiler). Until 2026-12-11 this section described it as built; `src/` has no such code. The interpreter of the IR ([../infrastructure/one_ir.md](../infrastructure/one_ir.md), "Step 5") runs the same IR that such a mode would compile.

What it can write: only the outputs that `output_place` names, in the folder of the outputs, and the messages of the log. A recipe of modus takes the outputs as a tree.

The test that breaks the design on its first day: compile the same workspace with 1 thread, with 16 threads, and with 16 threads and the option `--schedule-seed=N`, which shuffles the order of the work queue with a seed. The outputs and the log of the build program must be the same bytes for each N.

## The interpreter

References returned by a `#run` keep their program symbol or backing allocation. Two views of the same byte keep the same address in subsequent runs and in native code. Writes to ordinary globals during a run do not change their native initial values. See [Results as constant data](../infrastructure/one_ir.md#results-as-constant-data).

An expression `#insert` has two parts: the source operand and the expression parsed from that source. Both count towards the nesting limit. Constant folding follows the checked expression in its generated file. Running the original insert again would ask the interpreter to fold the same node indefinitely.

- **It runs the SSA IR of the compiler** ([../infrastructure/compiler_architecture.md](../infrastructure/compiler_architecture.md), "The IR"), after the same front end and the same lowering as the machine code. So a procedure has one meaning: there is no second front end for compile-time code.
- **Its memory model is the target:** little-endian bytes and the layout of each target type, including the width of stored addresses. The interpreter uses host floating-point operations.
- **A load or a store through a pointer reads the place as bytes of the layout when the place holds a value of another type**: a byte of a buffer, a field. `unaligned_*`, `volatile_*`, `atomic_*` and `read`/`write` take this one path (`ct_pointer_load`, `ct_pointer_store`). A place of the type of the pointer keeps its value whole, with the addresses that it holds. A union is its variant, then the tag of its layout. Until 2026-12-10 `volatile_*` and `atomic_*` took the cell as a value of the type of the pointer, so through bytes they read and wrote one byte, and a union went to bytes as nil.
- **`transmute` between two types of one size where one is no scalar reads the bytes of the layout of the value as the target**, as the code does: a union and bytes, a record and an array or an integer, bytes and an integer (`ct_eval_expr_transmute`). Between two scalars it converts the value. Until 2026-12-10 a pair that the interpreter did not know kept the value of the source, so `transmute(u32)[4]u8{...}` gave 0 (`tests/run_transmute_shapes.fm`).
- **An untyped integer holds 128 bits.** A value of the type `untyped int` keeps the high half of its two's complement in `int_hi`, also when the value fits in 64 bits: 0xFFFFFFFFFFFFFFFF is the low half all ones and the high half zero, -1 is both halves all ones. So an operator between two untyped integers, and a unary operator on one, works on 128 signed bits, and the conversion to a type reads the two halves. A typed integer of 64 bits or less keeps its value in `int_val` alone; an operator between an untyped integer and such a value works on the 64 bits of that type. Until 2026-12-10 an untyped integer that fit in 64 bits kept only `int_val`, so 0xFFFFFFFFFFFFFFFF and -1 had one form: where no type was expected, `0xFFFFFFFFFFFFFFFF * value` of a `u128` multiplied by 2^128 - 1 (`tests/run_untyped_wide.fm`, found by `formulatool fuzz`).
- **A loop over a place reads it at each step.** `for element in array`, where `array` is a variable, a field or an element of one, or a dereference, reads the element of each step from the place, as native code does, and gives the loop variable a copy of it: a write of the body to a later element shows when the loop reaches it. Another iterable, a constant or the result of a call, is evaluated once. Until 2026-12-10 `#run` evaluated the array as a value, a copy, before the loop (`tests/run_for_in_place.fm`, found by `formulatool fuzz`).
- **Addresses survive byte copies.** A pointer or view written to bytes and read back must still identify its target.
  `tests/run_address_in_bytes.fm` checks `transmute` and `mem_copy`.
- **Each access checks its range.** A fault stops execution before the run can publish its result.
- **The IR interpreter keeps explicit call frames.** Resuming at the next instruction preserves reads made before a call and effects inside it.
  Procedure depth, IR steps and nested interpreter entries have separate limits. See [calls as data](../infrastructure/one_ir.md#calls-as-data).

## The state of the compiler

Field validators pass `type_info(T).fields[index].location` to `compiler.error`. See [field metadata](field_metadata.md).

- **`#run` executes during checking.** A newly reached procedure needs its checked body before lowering. An untaken branch cannot trigger a call.
- **A polymorphic procedure runs its checked instance in `#run`.** Only the checker unrolls `#for` and runs `#modify`, so the interpreter runs the instance that compiled code runs. Before a `#run` expression runs, the checker checks each of its calls that names a polymorphic procedure, as callee or as argument, as a body checks a call (`ct_check_polymorphic_calls`): this makes the instance. In a body, that check sees the local constants and adds no call to the procedure. A procedure that the expression calls is checked before it runs, so its own calls hold instances. A call in a generic body that the interpreter runs holds none, so the interpreter takes the instance from the cache of the checker by the bindings of the call (`ct_checked_poly_instance`); a procedure with `#modify` runs its instance only when the call holds it, as the clause rewrites the key of the cache. If no instance exists, the generic body runs, except when it holds a `#for`: then the `#run` fails at its place, with the name of the procedure. *Refused:* a second unrolling of `#for` in the interpreter, which would have to give the same nodes and facts as the checker. *Refused:* run a generic body with its `#for` skipped, which gave a wrong value with no error.
- **`#insert` of a string works at the level of the file and in a body.** At the level of the file, the inserts run after the collection of the declarations, in the order of the files. Their declarations join the source module, and a generated file can insert again. In a body, the statements share the scope and the defers of the insert. Each check of the body parses the text again, so each instance of a polymorphic procedure has its own nodes. Generated code sees the imports of the file of its insert, and imports nothing itself. `#insert` inside a record comes later.
- **`#insert` of a `Code` parses the tokens of its block again** at each insert, as new nodes with the places of the source: a fault names the line of the `#code` block, and two inserts, or two instances of a polymorphic procedure, have their own nodes. `Code` is `distinct u32` in the prelude; its value is the node of the block, a value of the compile only. The procedures that take a `Code` apart and build one (`compiler.code_*`) come with the build program.
- **A quotation records its immediate source.** Its byte offset belongs to the text that contains the quotation. That text can itself come from an inserted string. Adding its offset directly to a physical file then points into unrelated text. Diagnostics, `#location` and `#caller_location` follow each quotation to its source. For a generated string they continue from the insertion token. Name lookup still starts at the insertion site.
- **`base:compiler` runs at compile time.** A workspace compiles a root inside the build program. `output_write` writes only in the `--out` folder (`build/out` by default) and refuses names with `..`. A command without an output folder runs the build program and reports the same errors. In that case `output_write` returns `true` without writing.
- **Direct checks and compilation.** `workspace_check(w, root)` checks the root and its imports without emitting code.
  At `workspace_build`, pass the parent's demand policy only to an Add-mode child that requests emission and has an emit hook.
  A native inspection caller can request an image and keep full checks by using a full-check parent.
  Do not set this policy during the shared reset. The reset also serves declaration inspection and message waves.
  Both direct calls return a `Build_Result`. `code_add(w, source)` adds text to the root module.
  Each direct compile starts again from the sources and the added text in order.
- **Declaration order.** A workspace reports files in load order and symbols in registration order within each file. Registration can interleave files. Count eligible symbols by file, prefix the counts, then scatter symbols in registration order. Scanning every symbol for each file made report collection quadratic.
- **Incremental messages.** After a successful `workspace_begin`, the build program calls `message_next` until `Complete`.
  `Parsed` and `Typechecked` carry a declaration. `Phase` carries the boundary. `Complete` carries the result, including diagnostics on failure.
  A successful workspace generates code once, after the last round.
- **A missing name waits.** Retries preserve completed dependencies and effects. The last check diagnoses unresolved names with waiting disabled.
  See [message rounds](../infrastructure/units.md#message-rounds) for progress, diagnostic ownership and `message.checked`.
  In `examples/commands`, `main` uses `COMMANDS` and `run_command` before the build program generates them.
- **A procedure group waits as one declaration.** Publish its direct members in source order only when all names, nested groups and concrete signatures are ready. A later member can change the winner even when an existing member matches. Keep generic members lazy. Reject a recursive group on the active path.
- **Count paths only up to two.** Copying each nested list makes a chain quadratic and a shared branch exponential.
  Readers walk direct edges depth first with a private stack. Visit each symbol twice at most.
  The first visit preserves generic priority. The second keeps repeated concrete winners ambiguous and exposes duplicates to replacements and `#poke_name`.
  Keep no traversal state across probes. Demand follows direct edges on its own work queue because it needs only reachability.
- **A bare alias can delay a procedure group.** If the alias waits for its target, the group cannot know its member's kind yet. If the target never arrives, report the missing name at the alias. If the target is present and neither a procedure nor a group, report an invalid member at the group.
- **A terminal member error ends dependency checks for the group.** Continue reporting invalid or missing members. Leave the types of other declarations to their own checks so a failed dependency cannot discard an error already found in this group.
- **A wait belongs to the unfinished check.** Retain published types, completed defaults and saved `#run` results.
  An incomplete attempt cannot publish its body, diagnostics or speculative bindings. Its readers must wait too.
  If a declaration dependency prevents the return check, leave the body pending. The workspace must not count it as complete.
  A retry performs the return check before publishing the body and its definitive diagnostics.
- **Parallel waves and declared inputs.** An incremental workspace checks speculative body waves in parallel and checks waiting units in deterministic order. `compiler.input_file` and `compiler.input_folder` restrict pure workspace `#load` reads to declared paths. The built-in standard library can read its own bundled resources by relative path, including the export lists that the default Windows allocators need. Both the source and the resource must stay inside the built-in library. A project that replaces `std:` must declare its inputs. `result.inputs` lists the normalized paths and 64-character BLAKE3 hashes for source and `#load` files in path order. Cache manifests track `#load` files and invalidate the cache on edits. `--schedule-seed=<N>` changes the worker queue order to verify that outputs remain byte-identical.
- **The system of a workspace.** Resolve `.Default` from the parent's build target, even under `--impure`. The child receives the same system name in `target.OS` and `#config(TARGET_OS, ...)`. An explicit system overrides both. Match `Workspace_System` members by name: neither declaration order nor the values of `target.Os` define the mapping. `compiler.workspace_system(w)` reports the selected system before and after compilation. Reject an unrepresentable system instead of reporting Linux. Set `.Freestanding` for EFI so the image omits the hosted failure handler.
- **A build program reports an error with `compiler.error(place, message, help)`**: an error of the compile at `place`, a `Source_Place` that a writer takes with `#caller_location`, in the form of [diagnostics.md](diagnostics.md), with `help` as its `help:` note (none when it is empty). The run stops there, so the `assert` around the writer gives no second error. It returns `false`, so a writer writes `return compiler.error(...)`. Before, a writer returned `false` with no reason, and the build program stopped on its `assert`. A `Source_Place` of the call of a writer comes from its parameter `place := #caller_location`: in a run, as in compiled code, it is the place of the call. Before 2026-12-11 the interpreter evaluated `#caller_location` where the parameter declares it, so a writer named its own declaration. The head of the error moves from the `(` of the call to the start of its callee, as a diagnostic places its head.
- **A workspace of rounds checks the defaults of the context** in its first round, as `check_program` does during initializer checking (`check_context_default_values`), because the start of its program lowers them. Before 2026-12-11 a workspace of `workspace_begin` never checked them, so a start that wrote a default refused `main`. The default of `assertion_failed` of the system, which each workspace of Linux holds, showed it in the mode of modification of the step `cli`.
- **Modification mode.** Create the workspace with `compiler.workspace_create({mode = .Modify})`. Pass the current message's declaration to the edit procedure. If an edit fails, read `compiler.modification_refusal(w)`. `result.modifications` describes applied edits and their before and after BLAKE3 hashes. In this mode, `#run` waits for a called procedure's `Typechecked` wave to close so it always sees the replacement body.
- **A run uses virtual target addresses.** The checker commits the result and `#no_reset` storage together after success.
  An ordinary global keeps its program initializer. A returned pointer must identify live storage.
  See [results as constant data](../infrastructure/one_ir.md#results-as-constant-data) for views, shared objects and cycles.
- **Measure** (2026-12-02, host load about 100 on 16 threads): `fib(27)`, about 830,000 calls, takes 0.11 s of user time in the compiler built by clang `-O2`, and 2.2 s in the compiler built by chibicc.

## First-class compile-time scopes and `#expand`

An expansion starts with the compile-time bindings visible at the declaration. Its own arguments shadow those bindings and module declarations.
Check the signature, notes, defaults and body in that order of name lookup.
Evaluate explicit runtime arguments in the caller's scope, in the order written, including named arguments.
Then evaluate omitted runtime defaults in parameter order, before entering the body.
Lowering and completion follow the same checked bindings. A transfer in an argument skips subsequent arguments, defaults and the body on that path.
`Code` and `Scope` bind syntax at compile time. Inference and inspection of syntax do not change the caller's runtime capture state.
An expansion preserves the capture provenance saved when the caller evaluated an argument.
A closure created in the expansion uses the caller's frame. The caller can use it until that frame ends.
If the caller returns that closure, E5051 identifies the return that leaves the frame.
If an expansion declares another procedure, capture only visible bindings. The two procedures can share a body checker without sharing a lexical scope.

Procedures marked `#expand` expand inline at the call site with full hygiene by default: local names inside the macro never capture bindings in the caller. When a macro needs controlled access to a caller's lexical bindings, it receives a compile-time `Scope` parameter defaulted to `#scope_caller`:

```formula
alpha :: proc(c1 := #scope_caller) #expand {
	value := 19
	beta(c1)
}

beta :: proc(c1: Scope, c2 := #scope_caller) #expand {
	result := c1.value + c2.value // 23 (main) + 19 (alpha)
}
```

- **Composable across arbitrary nesting**: passing `c1: Scope` through `alpha` into `beta` distinguishes `main`'s scope from `alpha`'s scope without fragile one-level backtick escapes.
- **Compile-time-only type**: `Scope` exists only during `#expand`, `#run`, and `#insert` checking. Storing a `Scope` in a runtime struct or returning it from a runtime procedure is a compile error.
- **Exact-scope vs upward lookup**: `c1.name` resolves by walking upward from `c1`; an explicit local-only form (`c1.#local.name`) checks only `c1` itself so a missing caller binding never silently resolves to a module global.
- **Parallel determinism**: `#expand` and `Scope` only read and bind inside the calling procedure body, never mutating external top-level declarations, so parallel unit typechecking stays deterministic.
- **Parameter defaults use assignment rules.** Check each omitted default in the declaration's scope with the concrete parameter type. Record boxing and the failure status of `or_return` before lowering the argument in the caller.
- **Each expansion owns the value of its defaults.** The non-polymorphic declaration checks the expression without executing its `#run` operands. Each concrete call that omits an argument executes its copy. Type queries and probes check without executing the copy. If a dependency waits, resume with the same copy so completed runs keep their values.
- **A default cannot depend on itself.** Use the declaration's expression and the concrete polymorphic arguments to detect a cycle across expansion copies. A different specialization can still reach a base case. Reuse the ordinary default-cycle diagnostic.
- **`return` and `or_return` leave the expansion, not the caller.** The checker types the body against the results of the `#expand` procedure, so `return` gives the results of the expansion, and `or_return` gives the failure as its last result (false for a `bool`) with the named results before it; the code of the caller goes on after the call. Each leaves after the defers of the blocks of the body; a `defer` at the top of the body belongs to the block of the caller ([data_oriented_constructs.md](data_oriented_constructs.md), "Caller-scoped `defer` inside `#expand`"). Reason: a hidden return from the caller would make one call of an `#expand` procedure end the procedure that calls it, with a result that the checker never checked against it.
- **Named results inside an expansion follow the ordinary return rules.** Before running inner deferred actions, publish explicit return values or the propagated failure to the corresponding named results. Capture the outgoing values and the error decision before cleanup. Later writes change what subsequent deferred actions read, but cannot change the captured result. Keep top-level deferred actions in the caller's scope.
  An expansion with results needs a return on every normal path, even if it names its results.
  Use a bare `return` to publish the current named values. Reaching the closing brace cannot replace that return.
  A single 128-bit integer result occupies two words. Capture both in the expansion result slot and make both available to deferred actions before the caller reads the result.
  Nested expansions keep separate named results. Forwarding a call with `return` copies all its results. On failure, `or_return` propagates only the status and preserves the enclosing expansion's earlier named results.
  `first_named_ret` records the local count before result allocation. Publication adds the body’s local offset even for an empty range.
  This preserves the serial position when an unnamed inner expansion follows locals in the enclosing body.

## Refused forms

- **Native execution of compile-time code** (generate x86-64 for it and call it in the process of the compiler). It runs faster, but it gives compile-time code the addresses of the host and the whole memory of the compiler, and it needs executable memory, which a module of modus does not get by default. It is a possible later step if a measure shows that the interpreter takes more than 10% of a build of modus (`ROADMAP.md`, "Maybe").
- **A second language for the build** (a script language, a file of rules, a `Makefile`). The build program is formula, with the types and the tools of the language.
- **Messages in the order of completion.** They give a different log and different generated code at each compile.
- **A modification at any time** (any wave, any part of a declaration). A user of the old form can have run before the modification at one schedule and after it at another. The two windows of "The modification mode" close that hole.
- **A modification that the outputs do not show.** A reader of the source then reads code that does not run. The build record names each one, and the debugger points to the code that runs.
- **A printed copy of each generated or modified declaration.** A `Code` value already has a place in the source of the build program, which the reader has. Only a string has no place, so only a string gets a file.
- **A generated file only on an option.** A fault can occur in a build that ran without the option. The files hold the text of the strings only, so they are small.
- **Ambient file access at compile time.** The record of the compile does not name what was read, so a recipe of modus cannot reproduce it.
