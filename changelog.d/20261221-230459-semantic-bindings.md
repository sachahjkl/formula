type: Changed

**Check calls and contracts in parallel builds.** The editor tracks direct call signatures and the declarations behind names. Workers collect direct calls for effect checks. Perf collects declarations in file order without rescanning all symbols for each file.
