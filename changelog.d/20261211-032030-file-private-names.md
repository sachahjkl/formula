type: Changed

**A `@(private = "file")` procedure is named by its file**: symbol tables, debug information and backtraces write `./pair/a.fm.helper` where they wrote `./pair.helper`, so two file-private procedures of one name in two files of a module, and their procedure literals, closures and instances, no longer share a name. A file-private type in the name of an instance writes its file too, so `#procedure` of two instances for two such types gives two names (`shown$./pair/a.fm.Node`).
