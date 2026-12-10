type: Fixed

**`#asm` reads a scaled index register**: `[%rax + %rcx * 8]` encoded `[rax + rcx + 8]`, with the scale as a displacement; it now encodes `rcx` scaled by 8, as `[%rax + name * 8]` did.
