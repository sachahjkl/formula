type: Fixed

**Deferred switch reads**: A switch test or guard can clear a local capture before a deferred read. The compiler keeps captures on paths that skip the write.
