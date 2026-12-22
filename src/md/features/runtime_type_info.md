# Runtime type information

A type has one public shape. The checker constructs the same Type_Info object for constant evaluation and runtime lookup. A second registry can disagree about field offsets, signedness and union tags. It also requires startup code and synchronization.

Declaration flags describe the type itself. An alias shares its descriptor. A distinct type exposes its base through element.
Only an enum declared with `#specified` sets `Type_Info.specified`. Explicit values alone give no guarantee about later edits.
Only a direct field declared with `#as` sets `Field_Info.is_as`. Promotion through `using` adds no descriptor entries.
Read both flags from the checked layout when building a descriptor. This keeps generic instances independent of source spelling.

Only a reachable runtime lookup needs the static table. Its roots include implicit conversions to any and type IDs in constant aggregates. References use type IDs, so a pointer cycle needs no special fixup. The index follows type ID order, independent of worker scheduling.

Root collection reads the dense node type table. It inspects the symbol only at nodes checked as `typeid` values. At a checked `typeid_of` call, it reads the operand's type. At another `typeid` node with a type symbol, it reads that symbol's type. The collector also reads type IDs from constant values.

An enum qualifier keeps its binding for name tracking and has no expression type. This excludes the qualifier from the runtime descriptor roots. An enum name used as a `typeid` value keeps its expression type and contributes a root.

A named record keeps its kind and its name. Only distinct and atomic layers need unwrapping through element. Formatters keep the outer name and read the base representation. A union member has a numeric tag. A struct member has a separate string, struct_tag, which tools can parse without allocation.

A type name qualifies its declarations or enum members. A descriptor projection such as `field.type` or `field.owner` produces a type ID. Keep that distinction even when the checker encodes both with the same known type. A kind query on a type ID cannot select a declaration from the type that the ID describes. Unrelated record namespaces cannot change the result.
Resolve descriptor projections in the active iteration scope. The syntax graph does not store this distinction.
