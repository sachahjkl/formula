type: Added

**Support named/variadic/defaulted indirect calls and `#expand` `#caller_location` / discarded aggregates, and close remaining lowering-audit checker holes.** Indirect calls through procedure values and closures now support named, variadic, defaulted, and `#caller_location` arguments; `#expand` procedures now support `#caller_location` defaults and discarded aggregate results while refusing file-scope calls; and the checker now refuses `#simd` conversions with mismatched lane counts or aggregate sources, positional record patterns, and oversized array patterns.
