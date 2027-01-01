type: Fixed

**File scope in impure scripts.** A top-level `#run` keeps the imports and private declarations of its file. The requested target selects the root declaration branches. Diagnostics and location directives point to the source operand, quotation or insertion site.
