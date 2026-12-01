# Modules

## Purpose

The unit of code of formula is the module: a folder of source files with one scope. A module builds to a module file, the binary that modus loads and that a cache keeps by its key. A project uses another module by a copy of its source in its own repository.

## The terms

| Term | Meaning |
|---|---|
| Module | A folder of formula source files. Each file starts with `module name`. The files share one scope |
| Module file | The binary that a module builds to: the module file of the contract of modus, or a Linux executable |
| Root | The module that an output builds. The output gets what its root reaches |
| Included module | A module that a root imports as source: its code is compiled into the module file of the root |
| Imported module file | A module file that a root calls through its exports, by its hash |
| Key | The BLAKE3 hash of everything that a module file depends on ("The cache", below) |

- **No "package".** Odin calls a folder a package. formula calls it a module, the word of modus, so one word names the code and the contract names its binary a module file. The translator writes `module` in place of `package` ([../infrastructure/translator.md](../infrastructure/translator.md)).

## Two ways to use a module

| Way | How the build program says it | What crosses the border | Cost |
|---|---|---|---|
| Included (the default) | `import "collection:name"` in the source | Everything: polymorphic procedures, constants, inlining, the context | The code of the module is in each module file that includes it |
| Imported module file | `module_file_import(w, "collection:name")` | The exports of the module, in the call form `"c"` of the contract of modus: no polymorphic procedure, no inlining | One indirect call for each call; the code is in one module file, loaded once |

- **The default is the inclusion.** A library of modus (`modus:system`) is included in each module file today: its procedures are small, and the code of the system relies on their inlining.
- **An imported module file** is the form "a library as a module" of the contract of modus: the importer has an import slot for each export it calls, filled by the loader. The importer names the module file by its hash, never by a path.

## The copies of the source

A project commits a copy of the source of each module that it uses and does not own.

- **The build reads only the repository.** No package manager, no registry, no network at the build. The build program names each copied module as an input, so the build record holds its hash ([metaprogramming.md](metaprogramming.md), "Determinism").
- **An update is a commit.** A new copy replaces the old one, and the diff shows each changed line to a reader.
- **The copy holds its origin.** Each copied module holds the file `origin.fm`: one constant record with the repository and the revision of the copy. A reader finds the origin with no tool, and a build program can check it.

## The cache of module files

A module file is a function of its key. The cache keeps module files by key, so a build that finds the key of an output does not build it again.

**The key** is the BLAKE3 hash of:

1. each source file of the root and of each module that it includes, with its path, in the order of the paths;
2. the source of the build program;
3. the hash of the compiler;
4. the options of the workspace (mode, target features);
5. the hash of each module file that it imports.

**The inputs of compile-time code** are not known before the compile: a `#run` can `#load` an input. So a cache entry holds the list of the inputs that the build of the module file read, with their hashes. A hit needs the key and the hash of each input of that list.

- **Where the cache is.** On modus, the realisations of the recipes: the same mechanism, so formula adds no second store. On a Linux host, a folder that the build program names.
- **A hit skips the work of the output.** If each output of a workspace hits, the compile reads and hashes the source and does nothing else.
- **This is not incremental compilation**, which [../infrastructure/compiler_architecture.md](../infrastructure/compiler_architecture.md) refuses. Incremental compilation keeps results of declarations and invalidates them on a change: a fault of the invalidation gives a wrong build. A key names everything that the output depends on, so a hit is exact by construction, and nothing is invalidated.

**The test that breaks it**: build a root whose `#run` reads the input `table.bin`. Then change only `table.bin`: the cache must miss. Change one file of an included module: miss. Change the compiler: miss. Change nothing: hit, and the option `--cache-verify` builds the module file again and finds the same bytes.

## Refused forms

- **A key of the source of the module only.** The same source with another compiler, other options, another included module or another input of `#load` gives another module file. A key that misses one of them gives a wrong module file from the cache.
- **A package manager with a registry and a solver of versions.** The build then depends on the network and on the state of the registry. The copies make the build a function of the repository.
- **The imported module file as the default.** It stops inlining and polymorphism at each border, so the code of the system loses speed for no gain: each module file has its own address space or loads its imports once anyway.
- **A cache keyed by the times of the files.** A time says nothing on the content.

## Open questions

- **The projects outside modus**, such as a Linux tool in formula: the same copies and the same cache are the plan, with the folder of the cache named by the build program.
