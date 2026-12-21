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
