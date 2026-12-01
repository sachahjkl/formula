type: Changed

**No jump to the next instruction in release code**: a block that only passes control to the code after it emits nothing, and a jump into it falls through. `benchmarks/sort` falls from 952 M to 930 M instructions (C: 949 M).
