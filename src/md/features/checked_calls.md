# Direct calls before IR

A caller can survive a change to a callee body only when the compiler cannot inline that callee.
Require an explicit `force_no_inline` declaration and the same scalar ABI checks as the lowered cache.
Hash the binding spelling, declaration file and slot, and signature at each call site.
Symbol numbers belong to one compilation. Keep them out of the key and resolve them again on every lookup.

The unit of reuse is an ordered list of sites. A set of targets loses repeated calls.
Visit operands and arguments from left to right. Complete each call after its arguments and before its next sibling.
Keep the site slot and current target together. Reject duplicate sites and lists beyond the patch limit.

On the first lowering, compare the complete target sequence with the calls in the single IR block.
The position identifies each occurrence, including repeated targets. Keep its distinct IR value through selection.
Require the same value order and targets after optimization and one ordered relative patch per site.
If the checked sequence disagrees, only the independent lowered key can qualify.
On a hit, validate all offsets before copying bytes. Bind patch number N to the current target at position N.

## Compile-time arguments in generic calls

The specialization mask uses template parameter slots. Only a call that selects a template uses this mask.
A call through a procedure value already uses the runtime signature.

Positional arguments advance to the variadic slot. Each further positional argument uses that same slot.
Named arguments use their declaration slots, including compile-time parameters after a variadic parameter.
Use the variadic slot recorded during specialization to classify each positional argument in constant time.
Lowering, effect analysis and completion use the same classification to visit runtime arguments in source order.

An ordered type inquiry can keep a local template and its concrete signatures across required inputs.
Publish a signature with its specialization key and the scope needed to check its body.
A signature alone does not demand the body or any omitted default.
Direct calls and calls through `#procedure_of_call` share the same default state for that key.
Keep completed defaults when replay restores inspection state. A different key has its own default state.

## Operator operands

Each written operand keeps its node, its type for selection, and any remaining check.
A contextual operand needs the selected parameter type. An inspected peer or store value still needs its value checked.
A compound store uses the selected element type as an input with no value node.

Inspect a later operand only when selection needs its type to check an earlier operand.
An input that determines the later operand's type can run during inspection. Keep completed keys and branch choices for the value check.
Bind the selected operands in written order, even when a symmetric signature reverses their parameter positions.
Use the existing argument scope to keep completed runs and effects when binding checks an inspected operand.
An unrelated overload must preserve the execution count of a primitive comparison at any depth in a constant.
When the selected run needs a signature, keep the modifier decision at its call site.
The result can identify a forbidden operator before the run executes. Discarding the decision repeats the modifier for a primitive comparison.
Resolve a required choice in the scope that owns its names. Leave skipped operands and inactive branches untouched.
