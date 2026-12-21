# Analysis batches

One preparation pass fixes the registry and command-line options for all files.
Share a read-only plan within that pass. Compare the pack severity overrides,
the global severity and the style setting. The four checker marks only affect
diagnostics outside the pack. Never share plans across programs or revisions.

Keep callbacks in registry order, including callbacks with no matches.
Equal trigger lists borrow the same batch. Repeated kinds in a trigger
must contribute each node once. Count kinds before filling the batches so
the worker can reserve one exact block of node indices. Fill it in AST order:
concatenating lists by kind changes the order for mixed triggers.

Only the batch that A2007 reads after the join uses the worker result arena.
This applies even when an earlier callback owns the same trigger. Keep the
insertion position among the file's findings. All other batches expire when
the worker clears its file scratch.
