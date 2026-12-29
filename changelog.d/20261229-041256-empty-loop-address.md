type: Fixed

**A0002 ignores address uses in empty loops.** Taking the address of a local in a loop that cannot run no longer hides an unread write.
