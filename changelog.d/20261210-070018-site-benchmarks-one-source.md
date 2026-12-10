type: Changed

**The site shows the published benchmarks from one file**: the benchmarks page and the home page take their table and their ratio of formula to C from `benchmarks/results.tsv`, the results file of `formulatool bench`, which now starts with the commit, the date, the machine and the version of each compiler of the run; the site build stops when a benchmark has no row. The notes page of old ratios and the speedups by `--cpu` target are gone, and the root README links to the benchmarks page instead of repeating numbers.
