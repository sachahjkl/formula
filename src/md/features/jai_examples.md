# Generic code and compile-time operations from Jai

[The Way to Jai](https://github.com/Ivo-Balbaert/The_Way_to_Jai/tree/7cb2ea307ddb8594c84770c328462090093c5d43)
gives the examples behind these decisions. Keep the distinctions that affect
which program runs. Use Formula's pointer, import and procedure syntax. A
spelling that parses but does nothing is a failure, even in a probe.

## Procedure specialization

A `$$` value occupies one position in the instance key. A runtime argument
uses a distinct marker there and keeps its position in the runtime signature.
Only a constant removes a parameter. Never execute a call to decide this.
A probe must leave the template and its argument mask unchanged.

`#bake_constants` binds names from the signature, including result types.
Use declaration order for identity, even when the caller reverses the names.
`#bake_arguments` names declared parameters only. In `x: $T`, only
`x` is an argument. Use `#bake_constants` to fix the inferred `T`.
In `$T: typeid`, the caller supplies a type argument. Bind supplied types
before checking values, even when a dependent value precedes its type.
Remove only supplied parameters. Keep their bindings in scope for the
signature and body. A later call supplies the remaining arguments and
infers independent types. When a baked value names an unsupplied type
parameter directly, its concrete type constrains that argument. The
caller must still supply the type. Further bakes retain earlier bindings.
The result can enter an overload group or satisfy a concrete procedure type.

Resolve each supplied value in the caller, with the type from the declaration.
Match supplied inference patterns in the same order as a call. A concrete argument can give an earlier literal its type.
When a pattern binds `T`, a bare `T` checks the binding. Only an unbound name needs a constraint from a fixed value.
Before inferring a contextual callback, use a fixed bare argument to constrain any declared type that its inputs still need.
An earlier bake's constraint remains active for later bakes of that declaration. A new declaration can shadow it.
An inferred length and a declared value parameter of the same name share one key position.
The caller still supplies the declared value. Check that value against the length before publishing an instance.
Use the declared type in the effective key when a later bake confirms an inferred value.
Install fixed polymorphic bindings in the declaration scope before resolving dependent inputs and the reduced signature.
A declared value parameter shadows a capture of the same name before the bake binds it.
If a baked input uses that parameter in a dimension such as `[count]`, supply it in this bake or an earlier bake.
Only bindings fixed by the bake remove inference markers from the reduced signature.
Captured names remain in scope for references that the signature does not declare.
A complete bake uses the ordinary constraint decision. Apply the modifier before checking the predicates.
An incomplete bake retains its fixed polymorphic inputs for the later decision.
An earlier bake binds inputs to the modifier. It cannot fix the destination of an argument whose type depends on those inputs.
For a call or a later bake, check such an argument against the effective key. Keep independently typed values in argument order.
Use the effective destination when a complete bake supplies a value that needs type context.
Use the effective bindings for the signature, defaults and instance identity.
Recheck arguments fixed by an earlier bake with the same conversions as an ordinary call.
A fixed procedure name stays a symbol for a procedure destination. For a box or a union, store the converted value.
During ordered replay, a procedure relocation can reach a retained body without a source reference.
Make the body available to that replay. Keep the prior probe state for rollback.
If a parameter gets its type from a default, infer that type again from the effective bindings.
Keep the original slot of a fixed value. The completed specialization owns any converted slot.

Key each instance by the procedure and the supplied slots in declaration
order. Include the actual type argument even when it affects only the body.
Reordering named arguments must preserve procedure identity.

Calls and expansions follow the same rule. Match arguments to declaration
slots before inference. Bind explicit types and infer types from inputs
before checking a dependent constant. Resolve its parameter type in the
template scope with those bindings. Then restore the caller scope to check
and fold the argument. For example, `read(u8, 0x80 <<< 1)` rotates eight
bits, even when the value precedes the type in the declaration.
Only the selected instance can remove a constant `$$` parameter.

## What a signature promises

The four `Hash_Table` signatures in chapter 23.5 separate three questions:

- Which record supplied the type arguments? A bare record template in a
  parameter infers its instance. A pointer to that template infers the
  pointee. Each independent occurrence can infer a different instance.
  A repeated binding requires the same type.
- Which value reaches the body? `$T/Base` binds the complete type, including
  any fields outside a `using` path to `Base`. A plain field cannot prove
  membership. A direct `Base` parameter needs an instance of `Base` or an
  explicit conversion path marked `#as`. A `using` path can promote fields
  without authorizing conversion.
- Which operations need only a shape? `$T/interface Base` checks the visible
  fields and the applicable constraints of `Base`. It can accept an unrelated
  record with different field offsets. It must reject missing fields and
  inconsistent deductions. For `^$T/interface Position`, infer the common
  type of visible fields `x` and `y` privately. Keep the complete pointee
  as `T`. Only `Position($E)` introduces `E` in the procedure. Require
  all parameters to resolve and every `where` clause to hold.
  Infer nested arguments from the owning declaration and its stored
  arguments. For `Pack` with a field of type `Item(E)`, an `Item(int)`
  field supplies `int`. Apply `Pack` once per match through the ordinary
  record path. Compare its final fields after any rewrite. A rejected
  rewrite or a cycle leaves later candidates free to bind their own names.

An unresolved name never proves membership. Compare the declaration that
owns a specialization, including across imports and aliases. Check all fixed
arguments. Do not equate two templates by spelling or by layout. A rejected
candidate must not leave bindings for another candidate. The same relation
applies inside `compiles`, a group, an expected procedure type and `#run`.

A record instance owns its type and value arguments. A selection such as
`table.K`, `T.V` or `vec.N` can appear in the signature and the body.
It reads the instance key without loading the value. A type argument is a
type; a count is a constant. Neither takes a field offset. Bind named and
positional arguments to the same declaration slots before interning a type.
A partial specialization fixes a subset of those slots. Completing it must
give the same type as a direct application.

Both spellings of `#bake_arguments` store the same target and named arguments.
The checker follows aliases to determine if the target is a record or a
procedure. It classifies record aliases before resolving type applications.
Classification does not evaluate the arguments.

In the chapter 23 `TwoD` example, `#bake_arguments TwoD(M = 5)` fixes
`M` without choosing a value for `N`. Positions fill the remaining slots.
A name always refers to an original slot. An argument for a fixed slot is
an error. A later bake can fix more slots. A complete application fills
omitted slots from their defaults. A default sees earlier slots in the
record's declaration scope. An explicit argument uses the application scope.

Nominal and interface patterns place named arguments in the same slots as
applications. Partial records have no layout. Only a complete argument key
enters the layout and `#modify` checks. A failed probe must not publish
the type expression as a runtime descriptor root.

For an interface, map the arguments of each nested record by declaration
slot before inferring from its fields. A partial application fixes its own
slots even when an actual field suggests a different value. A bare pattern
can infer its open slots. An explicit application uses the declaration's
defaults for omitted slots. Compare the final field types in both cases.

An array length supplies a number. The declaration supplies its type.
For `[N]E` with `N: u8`, reject a length of 258 and expose the value 2
as `u8` when the caller asks for `$N`. Other value arguments, including
strings and enum members, use the same constant checks as a direct call.
A record cannot accept `2` as a boolean argument through an interface.
If the declared count is `u128`, intern the length as a wide value before
binding it. A nested record already supplies a typed key. Preserve both
words when forwarding that key to the enclosing procedure or to `where`.

Validate a complete record key after `#modify` and before publishing the
instance. Apply type constraints and `where` on this path for every caller.
A probe, a partial specialization and a direct application must agree.
A cache hit can reuse the result because only valid keys enter the cache.

A record application owns the decisions of its `#modify` block and its
`where` predicate by its concrete file, node, template and input bindings.
Keep completed `#run` results across a wait. Separate and nested written
applications own separate decisions. A refused `#modify` block discards
its decision.

## Custom iteration

`for &values` binds `it` to each element, just like `for &item in values`.
Only a leading `&` on the entire collection marks the binding. Keep address
expressions inside conditions and receivers intact. Parentheses distinguish
`for (&values)`, which passes a pointer and reads each element by value.
Computed runes, enumeration members and bit positions have no writable
element. Reject a reference to them before lowering the loop.

Keep the built-in loop for arrays and the other native iterables. For a record
or pointer, look up `for_expansion` in the caller's module first. If absent,
use the public expansion of the module that declares the receiver type.
This keeps unrelated imports out of overload resolution. An explicit
`for :name value, index in collection` selects that expansion even for arrays.
An import alias in `for :alias.name` selects a public declaration directly.
Store the identifier or selector as a child so a graph retains it.
Resolve an unqualified iterator name with the lexical rules of an ordinary
identifier. A local variable, constant, alias or type shadows any declaration
of the module with the same name. A local constant alias to a procedure or
procedure group selects its target with the same signature and selection rules
as the module name. Reject a local symbol that is not an `#expand` procedure or
group. Apply a group selection only to a procedure group. A direct iterator
expands with no group constraint.

Rank eligible expansions in a procedure group by the usual call rules.
Check the receiver against the final signature after `#modify` before
accepting a candidate. Defer a slice borrow until all candidates that
take the array have failed. A named iterator supplies the expected type
of a `#run` receiver. Selecting a member must not execute it twice.
Only the selected body can bind the caller's names. A failed
`compiles` probe must leave the next loop free to select another candidate.

The expansion takes the receiver once, the caller's block as `Code`, and
constant `For_Flags` (POINTER = 1, REVERSE = 2). The macro defines the
traversal and binds `it` and `it_index` at `#insert`. Bind the caller's names
to these locals in a child of the caller's scope. Keep the macro loop active
for break and continue. Put traversal updates in the loop post statement
when continue must advance the cursor. No field name describes an iterator.

The inserted block belongs to the caller. Its returns use the caller's
results, even when the caller is another expansion. A return in the traversal
only ends the expansion. Resolve jumps in the inserted block against the
caller's labels, switch cases and `#threaded switch` targets. Its iterator
denotes the nearest traversal loop at the insertion, even inside a switch.
Hide the expansion's other loops, switches and threaded switches. Keep the
physical cleanup scopes intact so each transfer runs the actions it crosses,
including the traversal's deferred actions. Nested expansions and repeated
insertions share the caller's targets. Follow the selected traversal in the
completion proof: it can skip the block, return locally, or transfer control
through the inserted block.

## Converting an embedded field

Only `#as` authorizes conversion. Either order with `using` also promotes
names. A value copies the selected field. A single pointer keeps the same
storage and adds the field offset. A null pointer stays null. Follow only
embedded records marked at every step. Do not follow a stored pointer to
find another record. Match the exact field type, including aliases. Two
paths to the same target make the conversion ambiguous, even at equal
offsets. Include the marker in anonymous record identity. Prefer a direct
overload. A constraint that binds the outer record keeps the whole value.

For a bare parameter such as `p: Position`, bind the exact instance first.
Otherwise search the same conversion paths by template declaration. Require
one path. Two paths are ambiguous even if both reach the same type. A single
pointer permits the same search on its pointee. A value can also supply
a stored pointer of the requested type without dereferencing it.
A slice, array or nested pointer cannot reinterpret its elements. The selected
instance supplies `p.E` in the signature and body. Only argument evaluation
projects storage, once, including in an expansion.

## Free operators (24)

An operator is a module procedure. Keep `operator` available as an ordinary
identifier outside that syntax. A record namespace cannot own an operator.
At least one operand must be a structure. A mutating operation takes a
pointer to the receiver and requires writable storage at the use site.
Never replace a primitive or string operation with a user procedure.

Resolve candidates in the caller's scope and the operand modules. Preserve
visibility and the identity of each module instance. A literal can take the
parameter type when its value fits. A typed integer cannot silently become
a float. A field projection through `#as` cannot introduce a candidate.
Select by operand types. A result type cannot resolve a tie.

When checking operands before selection, a sibling's type is a hint for
`#run`, including through a selected `#if` arm. It cannot require a typed
run to convert to the sibling's type. A numeric literal under `#run` or
`#if` can still fit the selected parameter, independently of the result
type. Check the condition and the selected arm in written operand order.
The inactive arm has no effects, and `compiles` does not execute a run to
choose an arm.

Only free operators can widen a typed numeric operand implicitly. Both
types must be integers or both must be floats. The parameter must be
strictly wider and contain every source value. A signed integer therefore
requires a signed parameter. Inspect the declared kinds before unwrapping:
an enumeration or a distinct type requires an exact match.

Keep the default type preference for literals. A widening is never exact.
Prefer an exact match to a widening, even in reverse order. Two widenings
are ambiguous regardless of their widths. Ordinary calls and assignments
keep their own rules. A compound index converts the written key once;
the getter and setter must still agree exactly on key and element.

Keep the source type on each operand. The selected signature supplies the
destination type to the existing IR conversions. An intermediate operator
result is already evaluated. Widen that value directly, including both
words of a 128-bit parameter, without visiting its syntax again.

For `#symmetric`, prefer a direct match when no widening is needed. When only the reversed order fits,
evaluate the original operands once from left to right. Change only the
positions of the arguments in the call. For instance, `scale() * point()`
must call `scale` first even when `point` supplies the first parameter.
The same rule applies in a generic body and in `#run`. Store the selected
procedure and argument order with the checked expression. Keep the written
order in the syntax tree and in FMDB.

The checker already keeps one optional byte per node for array borrows.
Use that byte for call flags. An argument can borrow an array while its
own call uses reversed operands. An inspected call keeps its symbol but
has no execution effects. Clear all three flags with the other annotations
when a probe ends or a worker retries a body.

The integer example in chapter 6 and the free operators in chapter 24
share `<<<` and `>>>`. These binary rotations have shift precedence.
Resolve a free operator before applying the scalar integer rules. A
native rotation uses the left operand's width and keeps its type. The
count follows the shift rules. Only its low bits matter, even for a
128-bit count. Use complementary counts modulo the width so zero and
whole turns preserve the input. Both shifts move bits logically, including
the sign bit. Evaluate each operand once before combining the shifts.
Keep `~` for XOR and `^` for pointers. There are no rotation assignments.

A declaration or a value parameter can supply the width before the
checker has annotated the operands. Carry that context through integer
expressions in both constant walks. A typed left operand keeps its own
width. For an untyped left operand, check that it fits before rotating.
Without an integer context, rotate at the width of `int`. A call in a condition or count must preserve that width.
Defer the range check until the enclosing expression has supplied its type, as for saturation.
The count has its own unsigned context. Check an untyped count against
`uint` before reducing it. An explicit `u128` count keeps both words.
Never store the context on shared syntax: two instances can require
different widths for the same expression.

Append both token categories after the existing FMDB categories. The
binary expression and the IR need no new node or instruction. Reject
arrays and SIMD vectors until their rotation semantics are defined.

The object example separates value access, mutation and address access.
`[]` returns an element, `[]=` stores one and `*[]` returns its address.
An indexed compound assignment evaluates its receiver and index once.
The address must refer to the original element after the call returns.
Plain assignment and short-circuit logic retain their language semantics.

A read takes a structure by value. A store, an address request and an
in-place update take a pointer to a writable structure. Explicit calls
supply that pointer. Implicit calls borrow the place, never a temporary
copy. A field write through an indexed element needs the address operator.
A getter alone does not make an element writable.

For a compound assignment to a structure, try the mutation first. Only
the absence of a match permits the corresponding binary operator. An
ambiguous mutation is an error. Select the binary operator by its operands
before requiring its result to have exactly the receiver type. Explicit
calls to a mutation never use a binary operator.

Save the destination once. For a binary update, read the structure before
the right operand can change it. Reverse only the argument positions for
a symmetric match. Store the result after the call returns, since the
operator can observe the destination through another pointer. For an
indexed update the getter already supplied the saved value. Pass the
binary result to the setter with the original receiver and key.

For a derived update, diagnostics name the procedure that runs. Report
a deprecated `operator *` at `*=`. A setter still has a separate location
at the `=` of an indexed update. Keep replacement state separate for each
of these procedures, including a reversed binary call.

For a compound store, save the receiver address and the index value in
source order. Call the getter before evaluating the right operand. Apply
the operation to the saved value, then call the setter with the original
address and index. This protocol works without an address operator and
keeps the setter observable even when an address operator exists. The
getter and setter agree on both the key and the element type. An explicit
address request calls only the address operator. Keep these bindings on
the checked index and assignment, outside the persistent syntax.

Arrays and vectors use the native compound operation on the saved result.
A slice saves its descriptor. The native bulk operation checks lengths and
overlap and writes the referenced elements before the setter runs.
An intermediate index on a writable path needs an address to preserve
the identity of the nested receiver.

An atomic compound operation requires an address operator returning a
pointer to the atomic element. Use that address for the native atomic
read-modify-write. A getter and a setter on a copy leave a gap between
the read and the write. A concurrent update can be lost in that gap.
Do not execute either value operator on this path. If the getter needs a
wider key, prefer an address operator with the exact written key type.
Otherwise keep the key type selected by the getter.

## Lambda specialization

A lambda is a procedure template. Each parameter gets an independent type
from the call or the expected procedure signature. Grouping stays unchanged
unless the complete parameter list precedes `=>`. Keep the original tokens
and the procedure body in structured source. An expression supplies an
implicit return. A block uses ordinary returns. An inline lambda can take
its results from the expected procedure signature. Otherwise, infer the
number and types of results at the first return. A forwarded call contributes
each of its results, while a record or array stays one result. Use the same
field order and tuple layout as a declared procedure. Forward the values
without their names. Named results are locals of the original procedure.
Check later branches against that signature, including during compile-time
execution.
A named lambda shares one instance for each set of argument types. Its
result must stay the same regardless of which use the checker sees first.
If the first return has values but their types cannot be inferred, keep the
result invalid. A caller cannot use this instance as a procedure that returns
no values. Check independent expressions in later returns without using the
failed signature to check their result count.

In 22.6, `#bake_arguments` can name a lambda or contain it directly.
Lift the literal in its declaration scope before binding arguments.
Each step retains the constants and removes the bound parameters.
Even with no parameters left, the lambda still needs result inference.
Keep it as a template until a call or a procedure type selects its instance.
The local binding keeps the procedure symbol even when the template has no concrete signature.
Resolve that symbol before treating a missing type as a failed local constant.
Infer results from that body, so a first use cannot impose its result type.
Inside the body, `#this` takes only the remaining arguments.
Both parser paths must check for the arrow before opening a group.
This includes the parenthesized target inside `#bake_arguments`.

In the recursive callback (22.5), `#this` names the active instance of
the innermost procedure. A callback can use its expected signature before
the first return. A named lambda can establish its result with a base case.
When a conditional returns its base case first, that arm supplies the type
for a recursive call in the other arm. The two arms must agree.
Leaving a nested callback or a probe restores the outer procedure and its
bindings. Inspection selects the same instance as a call without running
the arguments. A caller code default retains the original call expression.

In the map example (22.7), infer the input type from the array first.
Use that type to specialize the callback. Its result binds `$R`, so a
callback that compares integers produces a boolean array.
Use the same capture boundary as a nested procedure: constants are available,
and a reference to a runtime local requires an explicit closure.

## Module instances

Discovery records the source path once. Each import owns two optional lists
of named arguments. The first selects a module instance. The second fixes
program parameters for every importer of that source, including importers
that omit the setting. Conflicting explicit settings fail.

Register names before specializing imports. Resolve explicit expressions in
the importer and defaults in the instance that declares them. This lets a
dependency read its caller's parameter and lets a default read an earlier
parameter. Use the ordinary constant evaluator and type checker. A type
argument must satisfy the same structural interface as a procedure argument.
Both the parameter name and its inferred type name denote the actual type.

Use declaration order and resolved values for identity. Compare an omitted
argument with the default of the candidate instance. Reusing the first
instance's default for all candidates loses dependencies between parameters.
Resolve a referenced import on demand. A cycle through completed parameter
values can reuse an instance. A cycle through a pending value has no key.
Keep pending imports on an arena stack. A lookup requests a dependency
and yields to the stack driver. Resume the caller after that edge binds.
Publish completed slots once. Never expose a partially constructed key.
The length of a path between distinct sources is not a recursion budget.
Charge only newly created instances of a repeated source on one ancestry
path to the compile-time recursion budget. Test for reuse before charging.
Keep the file path for diagnostics and export. Give each distinct instance
its own symbols, global storage and imports. Resolve edges against the finite
source graph so that a cycle cannot restart discovery. Keep instance state
out of FMDB.

An equal key reuses its instance. Every instance uses the reserved prefix
described in [Determinism](../infrastructure/compiler_architecture.md#determinism).
A default sees the completed effective prefix at first observation.
Keep published names stable. Use the complete key for output symbols.
A storage refusal stops the current import. A name collision stops the build.
Complete file copies and import edges before registering their declarations.

An import can bind a child to a nominal type of its unfinished parent.
The parent can then select a type of that child as a default. Resolving
values needs no recursive import here, but the effective keys form a cycle.
Wait until all imports bind before naming output symbols. Walk nominal
references from each root in declaration order. A repeated reference
denotes the same vertex. This preserves sharing without replaying defaults.
An external specialization can observe the same prefix for two types.
Keep its published string and derive its output name from the final types.

## Record namespaces

A generic record owns the syntax of its field expressions, even when it
declares no methods. A run in a field default belongs to that instance.
Reading the default from another call copies the field value. It does
not execute the run again. Each computed element owns the runs it
reaches, including when a later dependency suspends it.
Keep the concrete declaration across layout retries so completed runs
and the partial array retain their original bindings.

An omitted record argument runs before the instance key exists. Two
applications can reach the same instance after evaluating separate
defaults. Keep the default syntax with the application and parameter
until the argument supplies its value. Rechecking that application
must reuse its completed runs. Identify the application by its syntax
node. Unrolled iterations can share the same source token.

Keep member declarations separate from fields. A record with only one data
field keeps that field's size and offset. A nested type has one declaration
per owner. An alias, a pointer and a value select the same declaration.
A procedure takes its receiver explicitly. Resolve unqualified names in
the enclosing record before looking in the module.

`#poke_name Target name` makes a declaration visible through Target in
the requesting module. Keep the original symbol, including its access
rules. Merge procedure candidates only for that lookup. A second importer
must see the original group. Reject collisions with fields, parameters
and non-procedures. Store both names and member declarations in the graph.

Chapter 24.4 also extends an imported module with an operator family.
Keep the operator token on the reference. An ordinary name such as
`operator` still names a declaration. Select visible overloads from the
requester or an explicit source module. Reject repeated injections.
Read the same token sequence for declarations, calls and injections.
An injection needs no following delimiter. Keep the distinguishing token
for `[]`, `[]=` and `*[]`. Never treat the star in `*[]` as multiplication.
Pass the active body checker when matching each operator candidate.
An inferred literal, including the value of an indexed write, needs the
candidate parameter type and the caller's scope. Only the selected
operator binds the operand for evaluation.
Use the same operator index for qualified calls, unary operations,
updates and indexing inside generic procedures and expansions of the
exact target module instance. Ordinary bodies retain their lexical scope.
Carry the requester's scope through calls within that instance. Include
it in the procedure cache and symbol name. Two callers can use different
equalities for the same key type. Neither changes the target's exports.
Pass the scope to cache lookup and insertion with the same arguments.
A cached result is an opaque identifier. Even a recursive probe must
compare scopes without reading the symbol or its source file.
Follow public aliases of an extended procedure group for `Math.dot`.
Keep file-private additions in their original file. Other files of the
same requester still see the public group through its name and aliases.
Injecting that file's view through a public alias keeps the file boundary.
Two files can inject different private overloads for the same operands.

A qualified path can revisit the same declaration through aliases. Its
length is independent of declaration nesting. Store pending selectors on
the walk stack. Resolve the base once, then check access and follow aliases
from left to right. A failed step cannot restart lookup in the caller.
The two operands of `#poke_name` are paths by construction. They do not
consume the expression nesting budget. Keep that budget for value selectors.
A selector chain rooted at a named type in type syntax is also a path.
A specialization target can be a lexical member or a qualified procedure.
Check local bindings first, then use the same path lookup as a group.

In a member initializer, the type argument of `#bake_constants printer(T = #this)`
names the enclosing record instance. Each instance keeps its own procedure.
Apply the usual implicit conversions to its explicit arguments.
When resolving the members of an instance, finish layouts starting at that
instance. Visiting unrelated earlier records can reenter the alias that
requested the instance. Follow actual field dependencies as usual.
Key an extension by the concrete record type, even when two instances
share the same declaration because neither needs a member scope.

Keep each generic instance's member declarations in its own syntax copy.
The instance remembers the template symbol. A nested type or procedure
can refer to the template arguments after layout has discarded its bindings.
Resolve member aliases after registration. The first alias walk releases
its scratch arena and cannot retain instances allocated during that walk.

An inference request returns a checked type without evaluating its operand.
An ordinary request retains the declarations and layouts that give the type
its identity. Restoring the operand annotations lets a later value check
bind and evaluate it in its own context. Do not rebuild an inferred type:
its fields, element types and signature defaults can refer to the same
declarations. A speculative caller still owns rollback for its requests.
An instance built only to inspect a signature keeps its type metadata.
It has no checked body and cannot become an output root.
An executable call can reuse only a checked instance. Keep signature
queries out of the cache of repeated executable calls.

A record can request a declaration type while resolving a field. If
the request suspends the declaration check, keep the record identity
and retry its layout when that type is ready. Do not publish a layout
with unresolved fields.

When a probe releases files or symbols, discard the record instances
it created. Even a record with no members can hold a signature with a
default expression in a released file.

A selected modifier can return a record type, a pointer to it or a
`typeid` that names it. A constraint can also store a value in retained
storage. The result owns the declarations and instance keys that made
those identities. Keep the table positions reached by the constraint.
Discard the later signature trial. Recreating a record from its printed
name loses nominal identity and the declaration of its methods.
If the parent rejects the decision, restore its earlier positions.

Resolve a generic parameter from the instance key before looking for a
namespace declaration. A qualified parameter has the same value in a
signature, a constant and a procedure body. Reject a field or declaration
that reuses a parameter name. A member procedure keeps its own contracts
and recursion target, even through an alias or an injected overload.

## Global state after a run

In chapter 26.2.2, only the marked array keeps its four writes. Prefix a
mutable module variable with `#no_reset` to make its last successful
compile-time value the initial value at startup. A later run sees earlier
writes to marked globals. Ordinary globals start each evaluation and native
execution with their declared values. A probe or failed evaluation publishes
nothing. Use the same typed bytes and relocations as a `#run` result:
an address of a global must refer to that global in the next evaluation and
in the executable. Never store an interpreter address in native data.

A retained snapshot replaces the whole initializer. Its presence, not a byte
comparison, decides whether initialization has already run. A zero written
over a nonzero field survives the next run and startup. Retained roots share
one relocation map even when only one root appears in the current call.
Checking a global initializer can already have executed its `#run`.
Folding a later read must use that saved value. Rechecking an aggregate
call would otherwise publish its writes again, depending on read order.
A dynamic initializer runs in the current evaluation. Give it its own
frames and the reserved destination. This keeps changes to other globals
and shared allocations in the same transaction as the first read.

A standalone `#run { ... }` is a call to a parameterless procedure with
no result. Parse statements even when the only statement looks like a
field initializer. Use the ordinary procedure scope, control flow and
cleanup rules. A value cannot escape through a return. At module scope,
execute each block in declaration order with the other top-level calls.
An evaluation that cannot run must report an error.
A local run must finish during checking, even if its enclosing procedure
never runs. The native body must not replay the call or block.
A `compiles` probe checks a standalone call in statement position, including
a call with no result. It never invokes the callee.
The result type of an operation does not prove that its required operands
check. A dependency can leave an operand without a type and emit no new
diagnostic. The probe must still reject the operation.
An in-scope procedure signature can be checked before its ordinary pass.
Use the declaration type check, without checking the body. A projection can
also use type information alone. A reference that needs an unsettled
compile-time value cannot start a run to obtain it.

Chapters 17.9 and 22.6 ask whether a checked value is constant.
`is_constant` uses the same isolated scope as `compiles` but reports
operand errors. Only the constant folder and resolved constant bindings
can supply the value. A procedure reference such as `#this` names a
constant. A call or an unevaluated `#run` supplies no result to inspect.
A direct reference to a mutable global is not constant, even before its
type is known. The query checks that the name is bound without forcing
the type or initializer. Operations on the global still need valid operands.
Inside a `$$` specialization the binding decides the answer. Inspecting
the binding must neither evaluate the argument nor capture a runtime input.

In a value position, keep the existing expression grammar: a value block
ends in an expression, and a typed compound literal keeps its fields.

## Inputs of a run

In chapters 26A and 26B, the caller's runtime frame does not exist when
`#run` executes. Check references at the boundary of each run, including
an operand inside a probe. A parameter, named result or variable outside
that boundary has no value there. A local constant and a specialized
`$$` parameter have values. A procedure called by the interpreter owns
its parameters and locals. An inner run starts a new boundary.
The interpreter also needs the locals created by an expansion in the
operand. Give its wrapper exactly the range allocated during the check.
A static local already has a global symbol and needs no caller slot.
A statement that starts with `#run` still has this boundary. Discard its
result after checking. Keep a quoted expression's file and node when it
passes through a run so the interpreter can return the same syntax.

Type queries and quoted code do not read runtime values. Check inserted
code in the scope where it executes. A probe checks availability without
executing the operand. Report the first unavailable input at its use before
lowering. A failed evaluation must never leave an unbound run in native IR.

## Rewriting specialization arguments (26.10)

Run `#modify` in the declaration's module with mutable copies of the
inferred types and values. A type introduced only by a result starts
unbound. The block must supply it before the signature can be built.
Use `type_info` inside the block and its helpers so a query observes
the current value, including any earlier assignment.

Check the width of a value before passing it through a narrower local.
A rejected argument cannot become valid by truncation. Publish only
accepted arguments. Their final values determine the instance key,
the `where` clause, the fields, the layout and the procedure signature.
The application that requested a rewrite must never mutate a cached key.

A predicate call after `#modify` has the same meaning as a block that
returns that call. A predicate can return a boolean and a reason together.
A helper first checked by the interpreter still owns its locals when a
runtime call reaches it. A probe cannot publish a helper whose locals
will disappear at the end of the probe.

The block can reject a candidate with a reason. A probe or a losing
overload keeps that rejection local. Reentering an unfinished rewrite
is a cycle. Once the rewrite finishes, a recursive field can refer to
the canonical instance through a pointer.

Resolve a group against the final signature. A rejected rewrite cannot
supply bindings for the next member. For a procedure value, prefer a
matching concrete member, then the first compatible specialization.
An expansion runs in its caller and has no procedure address. Probe its
signature with the same constant and runtime arguments as a direct expansion.
If it wins, inspection fails instead of selecting another member.

A call can name a procedure even when it returns no result. Inspect the
outer call as a statement. Its arguments still need values. For example,
`#procedure_of_call operator []=(&box, 0, 42)` selects a setter without
storing the value. `typeid_of` still requires a value.
A procedure value needs a checked body for its selected callee. Check
only the signatures of calls inside its unevaluated arguments. If a
type query inspects the procedure value itself, it needs only the
selected callee's signature.

Only a call that specializes a template supplies its compile-time arguments.
A constant from `#procedure_of_call` already holds the selected instance.
Its first argument binds the first runtime parameter, even when the template
starts with an explicit type or a baked value.

## Observations that distinguish the operations

The examples below define the acceptance cases for the language changes.
Use the normal language tests for successful programs and the compiler's
diagnostic tests for rejected source. Assert the observed result. A test
that only builds a program cannot detect an ignored directive.

| Example | Required observation and counterexample |
| --- | --- |
| `monster\   _texture` and `hel\ lo` (5B) | Lookup and rename use the joined name. A duplicate collides. Strings and comments retain their own rules. Formatting twice gives identical source. |
| `FixedVector` and the four `Hash_Table` signatures (23.5, 26) | Infer pointer and value instances. Read type and count parameters. Reject mixed elements, unrelated records, unknown bases and wrong keys. |
| Named arguments and `#bake_arguments` (23) | Reordering yields one instance. Fixing some arguments leaves the others available. Reject duplicate, unknown and conflicting slots. Test procedures and records. |
| `using`, `#as` and `$T/interface` (12, 23) | Preserve the complete argument or project the embedded field as requested. Verify writes at a nonzero offset. Reject ambiguous paths. |
| `Vector2`, `Vector3`, `Complex` and `Obj` (24) | Verify both orders of a symmetric product, a generic square, indexed mutation and address identity. Reject primitive-only overloads, mismatched typed operands and invalid signatures. |
| Record members, defaults and `#poke_name` (12, 17) | Constants, types and procedures in a record namespace take no field storage. Check collisions, visibility, default construction and explicit overrides. |
| Named results and `#must` (17) | A bare return observes the declared initial values. Partial returns, `defer` and explicit values preserve result order. Reject invalid initializers and discarded required results. |
| `#specified`, `#deprecated` and signature directives (13, 17) | Require explicit enum values. Warn at a real use with the reason. Reject an unknown directive even when its procedure has no callers. |
| `#this` and `(x, y) => x + y` (17, 22) | Recursion selects its enclosing declaration. A lambda uses its call context and observes the capture rules. Reject ambiguous or incompatible signatures. |
| `$$` and `#bake_constants` (22, 23) | Constant arguments specialize. A runtime expression keeps its evaluation count. Different constants cannot share an incompatible instance. |
| `#procedure_of_call` and `#caller_code` (17, 26) | Inspect the chosen overload and the caller's expression without running an extra call. Check nested calls and expansions. |
| `#compile_time`, `#no_reset` and `#filepath` (26, 30) | Distinguish interpreted execution from native execution. Keep only the requested global state. Resolve the file at the expression's source location. |
| `#module_parameters` (8) | Two imports with different arguments keep separate declarations and state. Invalid argument names, types and missing values fail at the import. |
| `for_expansion` (26) | Exercise a user collection with a value, index and reference. Check mutation, early exit, continuation, reverse order and one evaluation of the collection. |

Keep controls for the existing equivalents: `@(require_results)`, `#packed`,
exhaustive and `#partial` switches, `fallthrough`, `#procedure`,
`proc "contextless"`, `#reverse for`, `for &`, `bit_set`, `#run`, `#code`,
`#insert`, `#modify`, `#expand`, `#scope_caller`, `#add_context`,
`push_context`, `it`, `it_index` and `#place`. A global `#config` cannot
stand in for two instances of one module. A procedure that accepts `Code`
cannot by itself make a record iterable.

Run the examples from text and from the stored graph. A graph must retain
the syntax needed for binding and diagnostics without placing checker state
in persistent source. The compiler must not recover a lost directive by
reading the text again.

Use the digit filter in `examples/jai_vector` as a combined check. One
module supplies a fixed vector and its iterator. A second instance drops a
different digit. Build from text, remove both modules, then build from the
pinned database with a different worker count. Check the exit code and
the executable bytes in each build mode. Export the graph and check that
the original token spellings, including alignment breaks, survive.

Use `examples/jai_operators` for the chapter 24 examples. An imported
`Vector3` tests both explicit and implicit operator lookup. The complex
number exercise supplies only `+` and `*`, yet uses `*=` and `+=`.
The final value must be `(6, -2)`. A separate `Obj` overload changes all
ten elements in place. Its seventh index must keep the same address.
Check the injected equality against a second instance without it. A public
alias of the `dot_product` group must also see the injected `Vector4` member.
Run these checks at compile time and in both native builds of the graph.
