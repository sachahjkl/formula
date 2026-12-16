type: Fixed

**Keep effects visible through indirect operations.** The checker tracks omitted arguments on fields imported with `using`, treats boxed callback storage as shared and rejects page allocation under `#no_alloc`.
