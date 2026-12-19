type: Fixed

**LPF document allocation failures.** The document store now rejects transfers if it cannot copy metadata or reserve text storage. Restart the transfer at offset zero. If an edit cannot allocate storage, the previous text and revision remain available.
