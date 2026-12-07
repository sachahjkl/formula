type: Fixed

**Demand-driven checking of anonymous procedures in global initializers.** Typecheck and emit synthetic procedures lifted before Pass 4 (such as anonymous procedure literals inside imported global vtables) and their transitive callees, and assert in codegen that every patched procedure target was emitted.
