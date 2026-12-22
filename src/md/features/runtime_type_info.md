# Runtime type information

A type has one public shape. The checker constructs the same Type_Info object for constant evaluation and runtime lookup. A second registry can disagree about field offsets, signedness and union tags. It also requires startup code and synchronization.

Declaration flags describe the type itself. An alias shares its descriptor. A distinct type exposes its base through element.
Only an enum declared with `#specified` sets `Type_Info.specified`. Explicit values alone give no guarantee about later edits.
Only a direct field declared with `#as` sets `Field_Info.is_as`. Promotion through `using` adds no descriptor entries.
Read both flags from the checked layout when building a descriptor. This keeps generic instances independent of source spelling.

Only a reachable runtime lookup needs the static table. Its roots include implicit conversions to any and type IDs in constant aggregates. References use type IDs, so a pointer cycle needs no special fixup. The index follows type ID order, independent of worker scheduling.

Root collection reads the dense node type table before it reads the syntax tree. Constant evaluation can annotate a `typeid_of` operand without annotating its call. Use the lexer's flag to skip the search for unchecked calls in files without that identifier. Checked calls and bare type values still use their semantic type and symbol.

A named record keeps its kind and its name. Only distinct and atomic layers need unwrapping through element. Formatters keep the outer name and read the base representation. A union member has a numeric tag. A struct member has a separate string, struct_tag, which tools can parse without allocation.
