# LPF execution policy

The default provider checks editor buffers and their imports without running
project code. The policy belongs to each checker program. The normal compiler
commands and action workers can check with their own policy.

The execution boundary applies to the whole graph. A collection name or a pin
does not grant trust. The checker folds static expressions and can keep the
type of a result without computing its value. It skips top-level runs, which
include build programs. It does not interpret calls or run specialization
blocks. When a declaration needs a computed value or generated source, the
checker can report that it cannot resolve the declaration.

Source `#load` directives cannot read files in this mode. This prevents a
project from reading arbitrary data or blocking the check on a special file.
The loader still reads source imports and project configuration.

Built-in rule packs ship with the compiler and can inspect the resulting
checked syntax. Project rule callbacks are native code, so the default provider
does not register them.
