# Benchmarks

Thirty-two programs show where the code of the release mode of formula is slower than the code of mature compilers. Fifteen are written in formula, C, Rust and Odin. Seventeen are written in formula and C: an adversarial gauntlet of twelve compiler stress programs, and five programs of the data-oriented constructs of formula. Why each program exists, and the decisions of the command, are in [../src/md/infrastructure/benchmarks.md](../src/md/infrastructure/benchmarks.md).

## The command

`./build/formulatool bench` builds each program in each language that its folder holds, runs each one 5 times, checks that each run gives the same result as C, and prints a Markdown table: the least cost of each language, the ratio of formula to C, and the geometric mean of that ratio.

- `bench --runs N` runs each program N times.
- `bench --cycles` counts the user cycles and the user instructions of each run with `perf stat -e cycles:u,instructions:u`, the process fixed with `taskset` on the last processor that the bench may use. The table then gives millions of cycles, and a second ratio of formula to C for the instructions. Without `--cycles`, the cost is the wall time of the process.
- `bench sort lz` runs only the benchmarks that it names.
- `bench` writes the table to `build/bench/results.md`, and each count to `build/bench/results.tsv`: lines `# key<TAB>value` for the commit (`-dirty` when a tracked file differs from it), the date, the machine, the kernel, the runs, the processor and the version of each compiler; then one line for each benchmark, with its result and a column `<language>_<measure>` for each language, `-` where the language is absent.
- `bench --compare <old.tsv> <new.tsv>` reads two results files of the same measure and prints, for each benchmark, the cost of formula in each file, its change, the change of its instructions under `--cycles`, and the ratio to C in each file, with the geometric means.

Run it in the dev shell `.#bench`: `nix develop .#bench -c ./build/formulatool bench --cycles`. The shell gives clang 18, rustc, odin, perf, taskset and setarch. Out of the shell, a missing compiler removes its column, and `bench` names it on the standard error. `bench` stops when `setarch` or `env` is missing, and `--cycles` stops when perf or taskset is missing. `test` does not run `bench`.

## Source editor

Run `taskset -c 6 ./build/formulatool bench-source` on a host with CPU 6 available. Choose an available processor on other hosts.
The release worker measures a batch of 80 deletions and a compiler rename without opening a window.
It compares private and in-place publication. A separate trial saves two drafts, reopens the second and commits it.
Each worker table reports nine trials in nanoseconds after two warmups. The last three rows give the median, p95 and maximum.
The benchmark uses the nearest rank for p95.
The runner checks the initial, saved, resumed and exported programs by comparing executables.
`history_ns` includes reading the file and verifying all four generations after Commit. It excludes formatting.
The runner compares each generation digest with the digest that the worker reported at publication.
`revision_graph_ns` measures the projection of those four operations into two revisions. It excludes layout and drawing.

The offscreen tests run 41 trials after two warmups per measurement. They use the source editor with a 720 × 400 software pixel buffer.

- **Ctrl+H:** Compare 256 and 8192 revisions with 32 tracks. Both views start 128 rows below the newest revision, at track 23 (zero-based).
  `layout_ns` measures layout of the prepared rows. `render_ns` measures one frame with the prepared layout. The runner checks pixels on the visible stems.
- **Replacement field:** Select the original value `17` with F2. `key_to_pixels_ns` measures one `4` text event through software drawing.
  The runner checks the new text and caret after the frame. It never applies the change.
- **Visible comment grapheme:** Compare a letter with two or 524,288 combining marks in one cell (5 or 1,048,577 bytes).
  `render_ns` measures drawing after the FMDB projection is ready. Both images include the fallback glyph and surrounding code.
  The runner checks the visible grapheme, the unchanged projection and pixel equality.

The timed frames do not call the project worker. No timing threshold determines the result.

The working set trial records 12 edits, 12 Undo operations and 12 Redo operations for names and integers.
The summaries include the first edit. For 12 samples, the median averages the sixth and seventh sorted values.
The nearest-rank p95 is the maximum. These operations share a working copy, unlike the independent publication trials.
Alternating two names or integers measures exact inverses after the first edit. A separate trial uses 12 distinct names.
It restores the original spelling only at the last step. Use this trial to measure renames without immediate reversal.
Before each edit, apply the same rename twice to the same parent. Alternate which check runs first.
Both checks validate export and build an index. The full check gets no previous index.
Compare scalars, declarations, references and scope targets in both directions outside the timed interval.
The worker then applies the edit with projection. The three timings are independent.
After the distinct names trial, the worker focuses on `analyzer_registry` and restores the whole graph nine times.
Both times include projection and index construction. Each step checks the selected occurrence and the number of visible declarations.
The alternating trials also undo six edits and make a different edit. Compare the total for those seven operations as well as the final edit alone.
An evicted index can delay the final edit. The graph, index and projection columns measure allocations separately.

The history trial checks 1,024 merges and 1,024 fast-forwards in memory. The compaction trial removes superseded draft saves.
Compare database sizes only for the same source revision, target and build options.
See [worker measurements](../src/md/features/structured_source.md#worker-measurements) for timing boundaries and reference results.

### Compiler database example

On CPU 6, the 608-file compiler at `9906cac8` produced a 15,852,357-byte database.
LZ4 saved 8,816,661 bytes across 8,635 of 19,538 objects. The two saves added 700 and 565 bytes.
Commit added 19,260 bytes. Compaction removed exactly the 1,265 bytes from the two saves.

| Operation | Median |
| --- | ---: |
| Draw History with 256 revisions | 371 µs |
| Draw History with 8,192 revisions | 371 µs |
| Type one digit and draw the result | 528 µs |
| Verify 1,024 merges and 1,024 fast-forwards | 14.8 ms |
| Rename in place | 464 ms |
| Publish the rename | 47 ms |

Drawing excludes layout. Median layout took 5 µs for 256 revisions and 122 µs for 8,192 revisions.
In the separate working set trial, six Undo operations took 839 ms after 12 renames.
The next divergent rename took 791 ms, including reconstruction of the evicted semantic index.
These last two values describe one sequence, not medians.

### Rename latency

Compare against `ca474ea0` on the same 596-file database, with a release worker on CPU 6.
The database pin is `1082ca889141f3bc0175de010c5597b6d03a30370988e528abd94774818f1e38`.
Run each sequence three times per worker. Alternate which worker starts. Each sequence starts with a fresh load.
The table gives elapsed milliseconds for 36 edits per worker, excluding load, draft saves and publication.

| Sequence | Previous median | New median | New p95 |
| --- | ---: | ---: | ---: |
| Alternate two names | 476.1 | 0.59 | 352.0 |
| Use 12 distinct names | 476.7 | 339.9 | 360.0 |

The first rename took 352–353 ms in the alternating sequence. The next 11 edits restored a checked parent.
For distinct names, the worker still checks the program and copies rows into a separate display buffer.
On the alternating run including navigation, peak display allocations rose from 319,829,024 to 327,169,056 bytes.
In a separate comparison after each edit, a fresh check matched 69,839 scalars, 13,308 declarations and 92,574 references.
The exported inputs and the projection of 340,841 rows matched the previous worker at every step.

### Editor indexes

Compare the three standard library indexes against `636ad8d1` with the same navigation trial in both workers.
Use the 596-file database and CPU 6 as above. Alternate the starting worker across three pairs.
Each value is the median of three trial medians in milliseconds.

| Worker operation | Previous | Standard library indexes |
| --- | ---: | ---: |
| Focus on 39 of 13,308 declarations | 39.75 | 38.38 |
| Restore all declarations | 368.91 | 343.29 |
| Rename with 12 distinct names | 340.52 | 341.51 |

The return to the whole graph includes a reusable highlight buffer. The rename timings overlap across trials.
Peak display allocations in the repeated rename trial fell from 327,169,056 to 325,071,904 bytes.

### Direct calls during a rename

Use the same database, CPU and three pairs as above. Run the same comparison code on both revisions.
Each cell gives the median of three medians for the 12 distinct names, in milliseconds.

| Check | `5fa7a805` | With direct return calls and declaration name reuse |
| --- | ---: | ---: |
| Full check without projection | 338.02 | 337.21 |
| Previous index without projection | 309.00 | 308.59 |
| Worker with projection | 343.61 | 341.83 |

Most of the difference between the two checks already existed before this change.
Both checks still run the global passes and build the binding and scope indexes.

### Rename dependencies

Repeat the three pairs on CPU 6 with the same 596-file database and release workers.
Each worker checks the graph on one thread. Alternate which worker starts each pair.
Values are medians of the three trial medians in milliseconds.

| Check | `9f9306d2` | With dependency checks |
| --- | ---: | ---: |
| Full check without projection | 337.37 | 325.47 |
| Previous index without projection | 308.69 | 274.17 |
| Worker with projection | 342.30 | 308.44 |

All 36 comparisons matched the full check for scalars, declarations, references and scopes.
The full check also benefits from walking the symbol table for declarations and sharing one temporary token buffer across files.

For the breakdown, measure thread CPU time in a separate run with `Check_Steps` and probes in `syntax_index`.
Each name runs twice with the previous index: once in the comparison and once in the worker.
The table gives the upper median of those 24 observations per phase in milliseconds.

| Phase | `9f9306d2` | With dependency checks |
| --- | ---: | ---: |
| Load syntax and prepare tracking | 10.99 | 11.05 |
| Register declarations | 4.08 | 4.08 |
| Resolve declarations | 20.91 | 20.97 |
| Check procedure bodies | 127.75 | 128.28 |
| Check warnings | 45.87 | 45.71 |
| Build bindings | 46.28 | 34.34 |
| Build scopes | 31.06 | 18.27 |
| Collect scalars and finish semantic queries | 9.91 | 0.48 |

The worker still scans resolved references for each file. Procedure checks and warning rules still account for most of the time.

### Direct calls and warning dependencies

Repeat the preceding protocol with three pairs of release workers on CPU 6.
All 36 incremental checks matched the full checks for scalars, declarations, references and scopes.
The first worker edit builds the token pair table. The full check runs without that table.

| Median time in milliseconds | `d60092c8` | With call and warning dependencies |
| --- | ---: | ---: |
| First worker edit | 333.61 | 336.57 |
| Worker with projection | 308.98 | 305.21 |
| Previous index without projection | 274.49 | 271.22 |
| Full check without projection | 326.03 | 325.54 |
| Procedure bodies (thread CPU) | 128.22 | 128.23 |
| Warnings (thread CPU) | 45.65 | 42.48 |

The first row uses the median of the three first edits. The CPU rows use 24 observations per version.
The extra call cases have no measurable effect on body time in this workload.
The warning filters eliminate work only when required adjacent tokens are absent.
The incremental check still exceeds the 50 ms target.

### Complete procedure coverage

On the same database, count entries to the statement check in `check_single_proc_body`.
Count a complete hit only when the body counter advances. Count prefixes separately.
With the binding rules enabled, each incremental check visits 6,711 bodies.
At `8866d062`, the file policy excludes 4,169 bodies before the syntax check.
Restoring parameter reads and tracing direct primitive and binary returns increases complete hits from 24 to 61.
Both versions reuse one prefix. The new checker still checks 1,357 multiple-result bodies and
4,090 bodies with a known unsupported trace. Other misses account for 1,202 bodies.

Use the three paired trials above for latency. All 36 comparisons matched full verification.

| Median time in milliseconds | `8866d062` | With binding rules during replay |
| --- | ---: | ---: |
| Worker with projection | 304.66 | 305.18 |
| Previous index without projection | 271.23 | 271.74 |
| Full check without projection | 325.74 | 327.42 |
| Procedure bodies (thread CPU) | 128.19 | 128.21 |

Coverage stays below one percent. The extra hits do not reduce median latency on this corpus.

On the current compiler at `13bcd8a4`, run `taskset -c 6 ./build/formulatool bench-source`.
The 12 distinct names took 274.07 ms with the previous index, 330.66 ms with a full check and
308.33 ms with the worker projection at the median. This run uses different inputs from the paired trials.
The field test measures software drawing only. The draft test edits the compiler in place.

| Operation | Median (ms) | p95 (ms) |
| --- | ---: | ---: |
| Field input through drawing | 0.541 | 0.551 |
| First draft save | 50.43 | 51.08 |
| Second draft save | 39.70 | 39.95 |
| Resume draft | 1,234.17 | 1,240.71 |
| Publish | 47.27 | 47.46 |

The database started at 15,877,361 bytes. The two saves added 700 and 565 bytes.
Commit added 19,260 bytes. The in-memory graph, exported text and published graph produced identical executables.

### Frozen graph scratch memory

Compare release compilers before (`dcd8394c`) and after the scratch allocation change on Linux amd64.
Use the same input tree and `--threads 1`. Run three pairs, reversing the order in the middle pair.
The table gives median elapsed time and peak resident memory from GNU time (`-f "%e %M"`).

| Operation | Before (s) | After (s) | Before (KiB) | After (KiB) |
| --- | ---: | ---: | ---: | ---: |
| Freeze a 257 MiB zero-filled resource | 3.09 | 2.97 | 1,324,036 | 800,740 |
| Freeze the 610 compiler files | 1.44 | 1.45 | 590,108 | 591,960 |
| Build the compiler from the database | 1.78 | 1.82 | 332,208 | 333,664 |

Use `source freeze main.fm --portable --database` for the resource. Use `src/driver --release` for the compiler.
Build each database with its printed `--syntax-digest`. Add `--release` for the compiler.
Both writers produced identical databases. All six compiler executables matched byte for byte.
During export of the 257 MiB fixture, Linux `VmPeak` fell from 5,515,912 to 4,467,532 KiB.
This measures virtual address space. The sampled resident peak rose from 268,192 to 270,620 KiB.

Run `./build/formula --threads 1 test tests/stress/structured_resource.fm --cache never` separately.
It writes a marker beyond 1 GiB and removes the original resource before export.
The previous writer failed during capture. A separate 1,025 MiB zero-filled resource produced a
1,074,810,229-byte database with a peak RSS of 3,159,960 KiB. The exported bytes matched the original.
At `b8a8f01b`, building an executable still hit the code generator's memory limit (`E7006`) from both inputs.

### Captured resource table

Compare the release compiler at `f60b3fc9` with the writer that encodes the resource table directly in the object.
On Linux amd64, load a 257 MiB zero-filled file with `#load`. Freeze the application with `--portable --database`.
Use `source show` to find an integer literal and change it from 7 to 8 with `source edit --in-place`.
Start each run with a fresh database. Use GNU time (`-f "%M"`) for each command separately.
Run two pairs in opposite orders. The ranges give both peak resident memory readings in KiB.

| Operation | Before (KiB) | After (KiB) |
| --- | ---: | ---: |
| Freeze | 801,740–801,764 | 801,056–801,100 |
| Edit | 1,063,672–1,063,732 | 800,912–800,980 |

Both compilers produced identical bytes at both steps. The edit appended 1,250 bytes to a 269,503,858-byte database.
The capture still holds the loaded resource, the encoded object and the output. The edit no longer needs a temporary copy of the table.

### Executables with a 1,025 MiB resource

The same stress test now builds and runs both executables. It removes the original source and resource
before the database build. A procedure marked `@(force_no_inline)` reads the last two bytes at runtime.
Constant indices alone let the optimizer replace the entire check with a constant and omit the resource.

Use the release compiler on Linux amd64 with `--threads 1` and `--cache never`. Freeze a database for
each mode. Time only the build with GNU time (`-f "%e %M"`). Run three pairs per mode and reverse the
input order in the middle pair. The table gives the median of each measurement.

| Mode | Input | Elapsed (s) | Peak RSS (KiB) |
| --- | --- | ---: | ---: |
| Debug | Text | 2.44 | 3,161,972 |
| Debug | FMDB | 5.66 | 4,211,188 |
| Release | Text | 2.46 | 3,162,236 |
| Release | FMDB | 5.68 | 4,211,452 |

Each executable had 1,074,803,696 bytes. Within each mode, both inputs and both thread counts
(`--threads 1` and `--threads 16`) produced identical bytes. The FMDB build keeps the database
alive while the checker makes a writable copy of each loaded resource.

### Source table growth

Run `./build/formula --threads 1 test tests/stress/structured_tables.fm --mode debug --cache never`.
Repeat with `--mode release`. The test generates 515 modules, 32,834 files and 33,345 imports before
the compiler adds runtime modules. At `73584cc0`, the text build stopped with `E3208`.

The test builds the text with 16 threads and freezes a portable database with one thread.
It deletes the sources and compares both the serial and parallel database builds with the text image.
It runs the parallel image. The original measurements below cover only the serial database build.
GNU time measured the entire test on Linux amd64 with the release compiler, including setup and cleanup.
Three alternating runs per mode gave these medians:

| Mode | Elapsed (s) | Peak RSS (KiB) |
| --- | ---: | ---: |
| Debug | 2.41 | 258,416 |
| Release | 2.42 | 258,412 |

### Parallel FMDB loading

Use the release compiler on Linux amd64. Build debug images with `--cache never`.
Keep the same portable database and the same text tree throughout the comparison.
For the compiler, use the 612 files from `f43fb9b4` and run the text build from the export root.
For the table test, keep the generated tree before deletion. It has 32,834 files plus five runtime files.
Exclude setup, freeze, export and cleanup. Alternate the two FMDB builds in each of five trials.
Read load time from the compiler and elapsed time from GNU time. The baseline is `42b78445`.

| Input | Threads | Text load (ms) | FMDB load before / after (ms) | Text total (s) | FMDB total before / after (s) |
| --- | ---: | ---: | ---: | ---: | ---: |
| Compiler | 1 | 85 | 339 / 339 | 0.80 | 1.05 / 1.05 |
| Compiler | 16 | 18 | 340 / 103 | 0.23 | 0.54 / 0.31 |
| Tables | 1 | 133 | 321 / 317 | 0.21 | 0.39 / 0.39 |
| Tables | 16 | 93 | 322 / 170 | 0.16 | 0.39 / 0.24 |

These are medians. All 60 images matched their respective text reference byte for byte.
At 16 threads, median peak RSS rose from 345,004 to 345,848 KiB for the compiler.
For the table test it rose from 116,064 to 117,856 KiB.
In a separate instrumented run, file decoding took 279 / 42 ms for the compiler and 176 / 25 ms for the tables (1 / 16 threads).
Opening the catalog and verifying history still took 103 ms for the tables at 16 threads.

### Catalog verification and graph ownership

Repeat the two fixed workloads above against `22f8e387`. Use the same candidate for text and FMDB.
Pin the single-thread runs to CPU 6 and the 16-thread runs to CPUs 0–15.
Reverse the order of the three variants on alternate trials. Use the shell clock for total time, including process exit.
Each cell gives the median of five debug builds with `--cache never`, in milliseconds.

| Input | Threads | Load: text / old FMDB / new FMDB | Total: text / old FMDB / new FMDB |
| --- | ---: | ---: | ---: |
| Compiler | 1 | 85 / 319 / 305 | 805 / 996 / 1,023 |
| Compiler | 16 | 18 / 103 / 50 | 231 / 318 / 266 |
| Tables | 1 | 131 / 318 / 250 | 211 / 394 / 326 |
| Tables | 16 | 91 / 170 / 60 | 165 / 242 / 134 |

All 60 images matched their corpus reference. At 16 threads, median FMDB peak RSS fell from 345,996 to 246,908 KiB for the compiler.
It fell from 117,848 to 89,188 KiB for the tables. Only the table workload at 16 threads beat text.
The single-thread compiler build took longer overall despite the shorter load.

Three instrumented runs at 16 threads isolated the catalog costs.
For 19,583 entries, whole-file verification fell from 22.49 to 3.03 ms and key uniqueness from 5.36 to 0.14 ms.
For 165,224 entries, verification fell from 41.71 to 5.25 ms and uniqueness from 52.61 to 1.56 ms.
These phase measurements precede removal of the extra graph copy.

### Syntax decoding and conversion

Repeat the compiler workload above against `143a8cb7`. Keep the same CPU sets, cache policy and alternating order.
Each time is the median of seven builds in milliseconds. All 42 images matched the same reference byte for byte.

| Threads | Load: text / old FMDB / new FMDB | Total: text / old FMDB / new FMDB |
| ---: | ---: | ---: |
| 1 | 85 / 304 / 239 | 806 / 1,023 / 958 |
| 16 | 18 / 50 / 39 | 231 / 266 / 256 |

The decoder checks each present field against its default while reading it.
The compiler reuses validated dense references as array positions. Sparse references still need an index.
At 16 threads, loading accounts for 21 ms of the remaining 25 ms difference.

### Streaming verification and token decoding

Compare with `e8e3f2a8` on both fixed inputs above, with the same CPU sets and `--cache never`.
Check token spans, categories and identity density during decoding. Process consecutive full BLAKE3 blocks up to the chunk boundary.
Verify the whole file, each compressed block and each canonical object as before.

Run each of the six orders of text, old FMDB and new FMDB once. The table gives medians in milliseconds.
The last column reports the first series of seven trials, which reversed the order on alternate runs.

| Corpus | Threads | Load: text / old / new | Total: text / old / new | First series total: text / old / new |
| --- | ---: | ---: | ---: | ---: |
| Compiler | 1 | 83 / 227 / 209.5 | 804 / 895 / 879.5 | 805 / 900 / 942 |
| Compiler | 16 | 19 / 40 / 37 | 231.5 / 256.5 / 253.5 | 233 / 257 / 255 |
| Tables | 1 | 131 / 233 / 228.5 | 209 / 309.5 / 304.5 | 209 / 310 / 305 |
| Tables | 16 | 91.5 / 59 / 58 | 164.5 / 132 / 131 | 165 / 133 / 132 |

All 156 images matched their references. At one thread the compiler load fell in both series.
Total time changed direction between series. In the first series, checking and generation together took about 48 ms longer with the candidate.
Two additional pairs on CPU 6 with `perf stat -e cycles:u,instructions:u` gave 9.807 versus 9.467 billion user instructions per FMDB build.
The hash loop alone saved about 17 million instructions. Its isolated wall time was inconclusive.

### Node decoding and graph validation

Compare with `4bfec0dd`. On CPU 6, use separate instrumented compilers for five direct builds of the fixed compiler.
Measure elapsed time around each operation with `os.monotonic_nanoseconds`. Report medians in milliseconds.
The timers add overhead. The rows exclude file I/O, declaration assembly and some allocations.

| Phase | Before | After |
| --- | ---: | ---: |
| Catalog and file pin | 24.63 | 23.61 |
| Compressed block checksums | 19.60 | 18.54 |
| Canonical object digests | 37.59 | 35.25 |
| LZ4 expansion | 11.81 | 11.16 |
| Token decoding | 10.01 | 9.04 |
| Node decoding | 43.94 | 34.08 |
| Node and link validation | 30.45 | 24.89 |
| Conversion to compiler arrays | 20.53 | 19.30 |

Only node decoding and validation changed. Use the other rows to gauge timing variation.
The decoder fills each node directly and prepares its edge mask during validation.
A four-lane BLAKE3 experiment took over 600 ms to load the compiler. The generated code shifted each lane separately.
Discard that experiment and retain all three levels of verification.

Repeat all six orders without instrumentation under the same conditions as above. All 72 images matched their references.
Times are medians in milliseconds.

| Corpus | Threads | Load: text / old / new | Total: text / old / new |
| --- | ---: | ---: | ---: |
| Compiler | 1 | 81 / 215.5 / 210 | 753.5 / 914 / 929 |
| Compiler | 16 | 18 / 36 / 35.5 | 232 / 252.5 / 252 |
| Tables | 1 | 131 / 228.5 / 225.5 | 210 / 304 / 303.5 |
| Tables | 16 | 92 / 59 / 58 | 166 / 131 / 132 |

In a separate six-order run with `perf stat -e cycles:u,instructions:u`, all 18 compiler images matched.
Median single-thread FMDB user cycles fell from 4.233 to 4.179 billion. Instructions fell from 9.040 to 8.977 billion.
The single-thread compiler build took longer overall in the uninstrumented run.

### Direct syntax tables

Compare with `8bbf62aa` on the same fixed databases. Each file with implicit identities supplies slots directly.
The decoder fills the consumer's arrays and checks links there. Files with explicit identities retain the identity index.
The independent three-node fixture needs just two allocations, one per output table.
Compressed files still use temporary space for expansion. Large graphs also need space for visits.

Use each of the six build orders once with the CPU sets and cache policy above. Report medians in milliseconds.
All 72 images matched the references byte for byte.

| Corpus | Threads | Load: text / old / new | Total: text / old / new |
| --- | ---: | ---: | ---: |
| Compiler | 1 | 83 / 210 / 189.5 | 805.5 / 929.5 / 910.5 |
| Compiler | 16 | 18 / 35 / 32 | 231.5 / 251.5 / 247.5 |
| Tables | 1 | 133 / 224.5 / 216 | 212 / 301 / 295 |
| Tables | 16 | 94 / 58.5 / 57.5 | 168 / 132.5 / 133 |

The one-thread FMDB compiler runs ranged from 874 to 938 ms before and 861 to 914 ms after.
On the compiler workload, the candidate beat the previous FMDB build in five of six pairs at one thread and all six at 16 threads.
In a separate six-order run on CPU 6, all 18 images matched.
Median user instructions fell from 8.977 to 8.730 billion. User cycles fell from 4.184 to 4.089 billion.

### Semantic reuse in Perf

Build the runner for each thread count. Use the same portable compiler database and pin as above.

```sh
for n in 1 16; do
  cpu=6
  if [ "$n" = 16 ]; then cpu=0-15; fi
  ./build/formula build tests/build_report_database.fm --release --cache never \
    -D MEASURE_WORKSPACE=true -D BUILD_THREADS=$n -o build/work-$n
  taskset -c "$cpu" ./build/work-$n "$database" "$pin" build/work-$n.elf
done
cmp build/work-1.elf build/work-16.elf
```

Open the 612-file graph and build its editor index once. Generate a reference with a full workspace check.
Alternate the order of six pairs. Compare every workspace executable with the reference outside the timer.
Total covers workspace load, check and generation. It excludes database opening, indexing and report inspection.
The workspace and CLI use different reachability roots. Compare images within the same build mode.

| Threads | Answers / complete bodies reused | Check ms: full / reuse | Total ms: full / reuse |
| ---: | ---: | ---: | ---: |
| 1 | 79 / 77 | 246.11 / 246.04 | 845.40 / 844.46 |
| 16 | 14 / 14 | 182.01 / 182.13 | 331.63 / 332.11 |

All 24 images matched. Both references had SHA-256 `64ee0e3f01f62e5812d048ddf5fa1a1856453f839ff9fd413311792c9b857790`.
The medians show no clear speed gain. Parallel workers check their own bodies without replay.

### Reusing machine code after an edit

Freeze `src/driver` from `2eb03275` with `--release --portable --database` (615 files, 15,943,802 bytes).
Use the runner above with two more arguments after the output path: `analyzer_registry analyzer_registry_changed`.
The runner populates the procedure cache on the original graph and destroys the report.
It then renames the procedure, checks the edited graph and builds a fresh reference without either cache.
Each pair compares a full build with a build using the edited index and the retained procedure cache.
Only eligible Linux amd64 release procedures can hit. Both paths lower current code and link a new executable.

| Threads | Semantic bodies / machine code hits | Check ms: full / reuse | Generate ms: full / reuse | Total ms: full / reuse |
| ---: | ---: | ---: | ---: | ---: |
| 1 | 77 / 8 | 248.09 / 245.67 | 1211.55 / 1213.02 | 1486.06 / 1486.09 |
| 16 | 14 / 8 | 183.96 / 182.92 | 160.54 / 160.51 | 373.56 / 372.28 |

All 24 images matched both references (SHA-256 `9fa81f6b34adc671b7624cb90371a5d2c87ea06607895c2142e810fa278e2bdf`).
The small differences do not establish a speed gain. Semantic and machine code hits can overlap.

For the CLI, export the original database and run from the exported tree.
Alternate six pairs with `--release --cache never` on the same CPUs. Measure wall time including process startup and output.
The CLI has no retained editor state. All 24 executables matched SHA-256 `906946e717b1222ea8ec460d95ce906f90f75a7d068f12c969b8e8625af1d15d`.

| Threads | Load ms: text / FMDB | Total ms: text / FMDB |
| ---: | ---: | ---: |
| 1 | 87 / 191 | 1549.5 / 1643.5 |
| 16 | 18.5 / 32 | 301.5 / 318 |

### Branches and loops in the Perf cache

Repeat the previous release experiment on the same 615 files, with the same rename and six alternating pairs.
The workspace now keys scalar leaf procedures by their complete lowered control flow.
Each run restored 403 machine code bodies, including 294 with multiple blocks. The previous cache restored eight.
The semantic checker reused 80 complete bodies at one thread and 14 at 16 threads.

| Threads | Check ms: full / reuse | Generate ms: full / reuse | Total ms: full / reuse |
| ---: | ---: | ---: | ---: |
| 1 | 270.46 / 267.39 | 1300.67 / 1297.09 | 1599.15 / 1593.44 |
| 16 | 182.29 / 182.70 | 160.98 / 160.41 | 372.04 / 372.32 |

Reuse finished first in all six one-thread pairs. The median fell by 0.36%.
At 16 threads, the median rose by 0.28 ms. Every build still lowers the current procedures.
Compare within each series because processor frequency changes between runs.

The separate CLI series used the original database and its export with the cache disabled.

| Threads | Load ms: text / FMDB | Total ms: text / FMDB |
| ---: | ---: | ---: |
| 1 | 85 / 192.5 | 1532 / 1641.5 |
| 16 | 18 / 32 | 300.5 / 316.5 |

All 24 workspace images and all 24 CLI images matched their respective references from the previous experiment.
The regression in `tests/build_report_database.fm` changes a sibling constant, then the loop bound.
It checks both index generations and verifies that the dependent branch loses its cache hit.

### Reusing checked bodies before lowering

Repeat the six alternating release pairs on the same 615 files after the same rename.
Each cached build restored 403 machine code bodies, including 294 with multiple blocks.
Of those 403 bodies, 62 skipped lowering at both thread counts.
The checker reused 80 complete bodies at one thread and 14 at 16 threads.

| Threads | Check ms: full / reuse | Generate ms: full / reuse | Total ms: full / reuse |
| ---: | ---: | ---: | ---: |
| 1 | 272.13 / 268.93 | 1301.25 / 1299.10 | 1601.25 / 1596.83 |
| 16 | 183.60 / 177.67 | 160.69 / 160.83 | 373.53 / 366.31 |

The comparison includes semantic reuse and both machine code lookup paths.
At 16 threads the median generation time increased by 0.14 ms.
The total times do not isolate the effect of skipping lowering.

The separate CLI runs disabled caching and used the original database and its export.

| Threads | Load ms: text / FMDB | Total ms: text / FMDB |
| ---: | ---: | ---: |
| 1 | 85 / 190 | 1528 / 1637 |
| 16 | 18 / 31 | 300.5 / 315.5 |

All 24 workspace images and 24 CLI images matched their respective references byte for byte.
In `tests/build_report_database.fm`, changing a constant and a literal return removes two hits before lowering.
Changing only the loop bound in the next edit removes one hit.

### Structure fields and direct calls before lowering

Repeat the same release rename on 615 files with six alternating pairs at each thread count.
Every cached run skipped lowering for 72 of 403 restored procedures, up from 62.
Of the 403 procedures, 294 had multiple blocks. Semantic reuse covered 80 bodies at one thread and 14 at 16 threads.

| Threads | Check ms: full / reuse | Generate ms: full / reuse | Total ms: full / reuse |
| ---: | ---: | ---: | ---: |
| 1 | 272.34 / 269.10 | 1301.12 / 1298.90 | 1602.00 / 1597.03 |
| 16 | 183.97 / 184.28 | 160.96 / 160.97 | 373.44 / 374.72 |

These pairs compare full builds with all reuse enabled. They do not establish a speedup from the ten additional hits.
The separate CLI pairs disabled caching on the original database and its export.

| Threads | Load ms: text / FMDB | Total ms: text / FMDB |
| ---: | ---: | ---: |
| 1 | 85 / 191.5 | 1531 / 1640.5 |
| 16 | 18 / 32 | 300.5 / 315.5 |

All 24 workspace images and 24 CLI images matched the respective references from the previous series.
In `tests/build_report_database.fm`, `reuse_field_and_call` swaps two equal-sized fields and changes a non-inline callee.
Removing `@(force_no_inline)` then invalidates both the caller and callee while the callee body stays the same.

### Dense syntax shapes and semantic accessors

Compare release compilers built from e2835607 and this change on Linux amd64.
A single-thread cycle profile of the fixed FMDB build attributed 3.95% to BLAKE3 compression and 3.26% to syntax table decoding.
A separate `formula check src/driver --release` profile attributed 5.80% to expression checking and 4.57% to `semantic_node`.
The reader now prepares outgoing links once per short shape. The checker expands node and token-kind accessors at their call sites.

Use six rounds per thread count, with three rounds in each relative order for each pair of variants.
Pin one thread to CPU 6 and 16 threads to CPUs 0–15. Use `--release --cache never` and compare each executable after timing.
The first series uses the previous 615-file export and its pinned database.
The second freezes the candidate's 615 files and builds the same sources with both compilers from the repository root.
Each pair of medians below gives baseline / candidate. Wins count strictly faster candidate totals.

| Corpus | Threads | Input | Load ms | Check ms | Total ms | Wins |
| --- | ---: | --- | ---: | ---: | ---: | ---: |
| Fixed | 1 | Text | 81.5 / 81 | 145.5 / 144 | 1454 / 1485 | 2/6 |
| Fixed | 1 | FMDB | 191.5 / 175 | 155 / 143 | 1642.5 / 1524.5 | 5/6 |
| Fixed | 16 | Text | 18 / 18 | 105 / 107.5 | 297.5 / 300.5 | 0/6 |
| Fixed | 16 | FMDB | 31 / 30 | 108 / 107 | 317 / 315 | 5/6 |
| Repository | 1 | Text | 86 / 83.5 | 209.5 / 187.5 | 1611.5 / 1500.5 | 6/6 |
| Repository | 1 | FMDB | 187 / 175 | 201 / 188 | 1661.5 / 1590.5 | 5/6 |
| Repository | 16 | Text | 19 / 19 | 120 / 119.5 | 315 / 315 | 2/6 |
| Repository | 16 | FMDB | 32 / 31 | 120.5 / 119 | 331.5 / 330.5 | 3/6 |

Single-thread totals varied by more than 100 ms within some variants. The median differences include that variation.
In three separate counter pairs, the fixed FMDB build used 14.127 / 13.994 billion user instructions and 7.484 / 7.445 billion user cycles.
Repository `formula check` used 2.613 / 2.527 billion user instructions, including loading.
With `--no-analyzers` it used 2.128 / 2.128 billion. The fixed export check used 2.124 / 2.124 billion with default settings.
Across both thread counts, both compilers emitted identical diagnostics for 26 warnings in four fixtures.

Repeat the previous Perf rename separately. Full / reuse totals were 1596.61 / 1593.28 ms at one thread and 371.63 / 371.98 ms at 16 threads.
With reuse, checking took 264.72 and 182.77 ms respectively. All 12 cached runs skipped lowering for 72 of 403 restored procedures.
All 96 CLI images and 24 Perf images matched their respective references.

### Integrated reader, analysis plans and call batches

The preceding series measured the intermediate reader and expanded accessors.
This series compares e2835607 with the integrated change, using the same six rounds and CPU sets.
The reader borrows declaration spellings and validates their roots in file order.
Analysis workers share a rule plan and fill contiguous batches. Perf tracks repeated and nested calls in evaluation order.
The fixed input has 8,858 reachable procedures. The new repository snapshot has 8,877.
Both have 615 files. The repository snapshot pin is `4ab7d9f6f90393dfd85bd9dba50de1b9c349c0842496fe517becb26c63bb067f`.

| Corpus | Threads | Input | Load ms | Check ms | Total ms | Wins |
| --- | ---: | --- | ---: | ---: | ---: | ---: |
| Fixed | 1 | Text | 83 / 81.5 | 150 / 143.5 | 1481 / 1484 | 2/6 |
| Fixed | 1 | FMDB | 192 / 169.5 | 155 / 152.5 | 1641.5 / 1570.5 | 5/6 |
| Fixed | 16 | Text | 18.5 / 19 | 107 / 107.5 | 300 / 301 | 2/6 |
| Fixed | 16 | FMDB | 31.5 / 28 | 107 / 108 | 315 / 313.5 | 6/6 |
| Repository | 1 | Text | 81.5 / 86 | 192 / 199 | 1503.5 / 1602.5 | 4/6 |
| Repository | 1 | FMDB | 188.5 / 164 | 201 / 185 | 1663.5 / 1586.5 | 6/6 |
| Repository | 16 | Text | 19 / 19 | 121 / 119.5 | 316 / 315 | 5/6 |
| Repository | 16 | FMDB | 31 / 29 | 120 / 119 | 331 / 328 | 6/6 |

FMDB loaded faster than the baseline in all 24 pairs. Single-thread totals varied by over 100 ms.
The repository text median moved in the opposite direction from the majority of its pairs.
The fixed FMDB build still took longer than text at both thread counts.

Three separate one-thread counter pairs gave these medians, in billions:

| Work | User instructions | User cycles |
| --- | ---: | ---: |
| Fixed FMDB build | 14.127 / 13.896 | 7.483 / 7.393 |
| Repository FMDB build | 14.841 / 14.482 | 7.833 / 7.703 |
| Repository text check, default rules | 2.614 / 2.486 | 1.261 / 1.219 |
| Repository text check, analyzers disabled | 2.129 / 2.129 | 1.013 / 1.016 |

All 26 JSON diagnostic events matched across compilers and thread counts.
The Perf runner now warms a new cache on the original graph before each pair, outside the timer.
Earlier series retained the edited cache after the first pair. The current semantic index still describes the edited graph.
Full / reuse medians were 1588.12 / 1586.45 ms at one thread and 372.54 / 372.62 ms at 16 threads.
With reuse, checking took 258.71 and 182.20 ms. All runs with reuse skipped lowering for 72 of 403 restored bodies.
The multiple-call regression restores six bodies, then five after swapping targets and two after allowing inlining.
All 96 CLI and 24 Perf executables matched their respective references.

### Reverse integer dependencies and parallel replay

Compare 61015f2b with the new checker on the same fixed input and CPU sets.
Use six balanced rounds, the release target and no compiler cache.
Times below are medians in milliseconds. Each pair gives the baseline, then the new checker.

| Threads | Input | Load | Check | Total |
| ---: | --- | ---: | ---: | ---: |
| 1 | Text | 86 / 83.5 | 156.5 / 149.5 | 1533.5 / 1532 |
| 1 | FMDB | 163 / 171 | 143.5 / 150 | 1514.5 / 1569.5 |
| 16 | Text | 19 / 19 | 108 / 108 | 301 / 300 |
| 16 | FMDB | 28 / 29 | 107 / 107.5 | 312.5 / 313.5 |

Cold CLI builds have no previous semantic index. Single-thread totals varied by more than 100 ms.
All 48 CLI builds matched the fixed reference.

Repeat the six Perf pairs after renaming `analyzer_registry`. Warm the machine cache from the original graph before each pair.
Compare full and cached builds of the edited graph. Exclude the edit and index construction from the timer.

| Threads | Bodies reused before / after | Check full / cached (ms) | Total full / cached (ms) |
| ---: | ---: | ---: | ---: |
| 1 | 80 / 80 | 260.46 / 258.60 | 1588.88 / 1583.65 |
| 16 | 14 / 44 | 182.40 / 182.56 | 372.53 / 372.27 |

All 24 Perf images matched the previous reference. Cached builds restored 403 machine bodies and skipped lowering for 72.
The extra worker hits produced no measurable checking speedup at 16 threads.

Test integer edits separately with `tests/semantic_workers.fm` and `tests/structured_semantics.fm`.
One edited return leaves 127 of 128 eligible bodies reusable. Two edits to the same sum invalidate one answer.
Three reads of a constant in another file invalidate two answers. A subsequent overflowing sum must match the fresh diagnostic.
These counts measure invalidation and replay. They give no timing for the edit itself.

### Local rename, contract checks and the complete Perf report

Compare 1428fb45 with the new checker on the fixed 615-file input above.
Build both Perf runners with the 1428fb45 release compiler and the same timing output.
Run the baseline first, then the candidate. Each runner alternates six pairs of fresh and cached builds.
Use CPU 6 alone or CPUs 0 through 15. Rename `analyzer_registry` to `analyzer_registry_changed`.
Read the check bands from the finished report. Also time the whole `inspect.compile_frozen` call with a monotonic clock.
This includes report collection after code generation. It excludes opening FMDB, editing, indexing, comparing bytes and destroying the report.

| Cached build, median ms | 1 thread before / after | 16 threads before / after |
| --- | ---: | ---: |
| Resolve declarations | 20.66 / 20.30 | 16.85 / 16.62 |
| Check procedure bodies | 129.22 / 129.29 | 86.36 / 86.45 |
| Check contracts | 61.84 / 52.17 | 61.06 / 14.13 |
| Check warnings | 36.63 / 36.63 | 6.54 / 6.94 |
| All checks | 259.20 / 249.17 | 182.00 / 135.23 |
| Load, check and generate | 1585.78 / 1577.78 | 372.29 / 323.70 |
| Complete report | 2043.17 / 1848.69 | 852.90 / 596.91 |

The candidate's fresh checks took 251.70 and 134.55 ms. Cached runs restored 80 and 44 semantic bodies, respectively.
The contract walk accounts for most of the check reduction. The cached 16-thread check remains above 50 ms.
The two separate editor index builds took 272.90 and 271.97 ms before, 272.37 and 276.08 ms after.
Each runner builds that index only once, outside the pairs. These samples do not demonstrate faster indexing.

In separate 16-thread runs, sample user cycles at 499 Hz over the whole Perf runner.
The old declaration collector accounted for 6.59% of samples. The new collector fell below the 0.01% report threshold.
The effect walk took 1.58% and 1.61% of sampled cycles. Parallel discovery reduces elapsed time while workers still perform the walk.

Repeat the six balanced CLI rounds with release builds and caching disabled.
Each pair gives the baseline, then the candidate. Wins count lower candidate totals.

| Threads | Input | Load ms | Check ms | Total ms | Wins |
| --- | --- | ---: | ---: | ---: | ---: |
| 1 | Text | 83.5 / 82.5 | 150 / 149 | 1493 / 1536.5 | 2/6 |
| 1 | FMDB | 170.5 / 164 | 149 / 143 | 1567.5 / 1512.5 | 4/6 |
| 16 | Text | 19 / 18 | 108 / 107 | 299.5 / 299 | 3/6 |
| 16 | FMDB | 28.5 / 29 | 107 / 107.5 | 312.5 / 312.5 | 2/6 |

Single-thread totals varied by over 100 ms. At 16 threads FMDB still trails text by 13.5 ms.
The 48 CLI builds and 48 Perf builds matched their respective executable references.
All 26 JSON diagnostic events matched across compilers and worker counts.
Changing a shared alias invalidates two callers of the same procedure, including one with two calls.
The next check reports no signature invalidations. Rebinding a constant with the same value invalidates two readers.

### Body retries and local scope indexing

Compare bb01d359 with the same timing instrumentation against the extended worker replay.
Use the fixed input, rename and six pairs above. Both runners use the bb01d359 release compiler.
For each runner, rebuild the editor index six times on one thread from the same parent and child.
Reset the result arena between samples. Pool the twelve samples per revision.

| Median ms | Before | After |
| --- | ---: | ---: |
| Editor index | 268.54 | 260.15 |
| Setup through the first check boundary | 11.46 | 11.41 |
| Procedure bodies in the editor | 124.76 | 123.90 |
| Warnings in the editor | 41.46 | 41.28 |
| Index tables and scratch release | 59.32 | 51.69 |

| Cached Perf, median | 1 thread before / after | 16 threads before / after |
| --- | ---: | ---: |
| Replayed bodies | 80 / 80 | 44 / 68 |
| Body pass, ms | 130.26 / 129.63 | 87.21 / 86.67 |
| All checks, ms | 251.01 / 248.78 | 136.34 / 135.19 |
| Load, check and generate, ms | 1577.69 / 1577.84 | 324.30 / 322.88 |
| Complete report, ms | 1850.93 / 1849.46 | 597.98 / 596.01 |

At 16 threads, the first wave deferred 1,454 of 8,367 attempts in 7.56 ms.
After 16 serial checks, the second wave deferred 1,382 of 1,438 attempts in 1.84 ms.
A separate instrumented build counted first aborts. Uncached polymorphic instances and macro expansions led both waves.
The fresh 16-thread check took 134.52 ms. More replay did not establish a speed advantage over a fresh check.

In six balanced CLI rounds, text and FMDB took 1,479 and 1,509 ms at one thread.
At 16 threads both revisions took 298 ms for text and 311 ms for FMDB.
All 48 CLI builds and 48 measured Perf builds matched their respective references.
All 26 JSON diagnostic events matched across both revisions and thread counts.

### Retry only after a specialization lookup can change

Compare 537219d3 and the revised scheduler with the same runner counters, fixed input, rename and six pairs above.
At 16 threads both first waves deferred 1,454 of 8,367 bodies.
The retry counters sum all retry waves. Subtract completed retries from first-wave deferrals to include all serial work after that wave.

| 16 threads | Before | After |
| --- | ---: | ---: |
| Worker retry attempts | 1,438 | 257 |
| Completed retries | 56 | 178 |
| Failed retries | 1,382 | 79 |
| Bodies checked serially after the first wave | 1,398 | 1,276 |

| Cached Perf, median ms | 1 thread before / after | 16 threads before / after |
| --- | ---: | ---: |
| Body pass | 129.16 / 129.10 | 86.30 / 84.87 |
| All checks | 248.68 / 248.33 | 134.60 / 133.44 |
| Load, check and generate | 1573.44 / 1572.63 | 321.60 / 320.43 |

In six balanced CLI rounds, the median text build changed from 1,483.5 to 1,535 ms at one thread.
FMDB changed from 1,621.5 to 1,514 ms. The single-thread timings varied too much to establish parity.
At 16 threads text changed from 298.5 to 297.5 ms and FMDB from 311 to 311.5 ms.
The 48 CLI builds and 48 measured Perf builds matched their respective references.
All 26 JSON diagnostic events matched across both revisions and thread counts.
The separate 1,024-body test mixes direct specializations with expansions, context reads and conversions to `any`.
It compares executable bytes, runs the program and checks two late diagnostics.

### Parallel preparation of template copies

Compare 91386af7 with the same fixed input, rename and six pairs above.
The editor records requests for generic procedure instances and expansions.
Perf uses the requests only for scheduling. Each worker prepares private nodes from the current template.
The coordinator assigns file and symbol numbers only for actual calls.

In separate instrumented builds, time each procedure cache miss, expansion and subtree clone.
Subtract nested intervals from each enclosing interval. The clone interval includes file creation and fresh annotations.
The following medians measure serial time. They exclude the work moved to the first worker wave.

| Serial creation, median ms | Calls | 1 thread before / after | 16 threads before / after |
| --- | ---: | ---: | ---: |
| Procedure specialization | 2,462 | 26.46 / 26.56 | 26.61 / 26.29 |
| Expansion | 2,068 | 4.69 / 4.71 | 4.73 / 4.81 |
| Subtree clone and file creation | 4,530 | 9.00 / 9.47 | 9.13 / 2.31 |

Each cached 16-thread run consumed 4,526 prepared copies. The first wave took 7.56 ms before and 8.56 ms after.
Both versions checked 1,276 deferred bodies serially. The fresh candidate checked bodies in 85.06 ms at 16 threads.
The following measurements exclude the per-call timing hooks.

| Cached Perf, median ms | 1 thread before / after | 16 threads before / after |
| --- | ---: | ---: |
| Body pass | 129.50 / 130.21 | 84.81 / 79.28 |
| All checks | 249.19 / 249.73 | 133.02 / 127.41 |
| Load, check and generate | 1574.42 / 1577.67 | 320.19 / 314.40 |
| Complete report | 1845.46 / 1849.10 | 593.11 / 587.36 |

The CLI has no previous editor index. In six balanced rounds, the median text build changed from 1,429 to 1,481.5 ms at one thread.
FMDB changed from 1,621.5 to 1,568 ms. At 16 threads text changed from 296 to 297 ms and FMDB from 310.5 to 310 ms.
All 48 CLI builds and 48 measured Perf builds matched their respective executable references.
All 26 JSON diagnostic events matched across both revisions and thread counts.

### Reusing generic procedure signatures and bodies

Compare b601850a and the candidate on the same fixed input and rename.
A separate instrumented baseline splits the 2,462 specialization misses into exclusive intervals.
Each interval excludes nested creations and cloning. The medians use six samples per thread count.

| Serial work, median ms | 1 thread | 16 threads |
| --- | ---: | ---: |
| Resolve signatures | 1.90 | 2.02 |
| Check statements | 19.01 | 20.67 |
| Other specialization work | 4.56 | 4.87 |

The signature plan preserves field order and flags. The checker resolves dependent types again.
Body replay requires a complete local trace. A slice transfer derives all local types from the current slice.
The following runs exclude the instrumentation.

Each indexed candidate run reused 1,326 signature plans and 42 complete bodies.
Run the candidate, baseline, baseline and candidate in that order. Each run has six pairs per thread count.
Use the median of twelve indexed builds per version and thread count.

| Indexed Perf, median ms | 1 thread before / after | 16 threads before / after |
| --- | ---: | ---: |
| Rebuild the editor index separately | 260.17 / 260.90 | 260.76 / 260.13 |
| Body pass | 119.65 / 118.90 | 79.31 / 78.75 |
| All checks | 229.77 / 227.17 | 128.00 / 126.96 |
| Load, check and generate | 1469.03 / 1467.21 | 315.50 / 313.81 |
| Complete report | 1722.76 / 1720.31 | 589.03 / 587.13 |

The CLI has no previous index. Six balanced rounds gave these median wall times:

| CLI, median ms | 1 thread before / after | 16 threads before / after |
| --- | ---: | ---: |
| Text | 1532 / 1490.5 | 298 / 298 |
| FMDB | 1594.5 / 1623 | 311 / 311.5 |

All 96 measured Perf builds and 48 CLI builds matched their respective executable references.
All 26 JSON diagnostics matched at both thread counts across the two versions.

### Conditional transfers and compile-time loops

Profile af185071 on the same rename. In a separate build, time the preparation of each nonempty
compile-time loop from the subtree count through the construction of the iteration list.
Time each successful generic cache hit from the start of inference through argument binding.
Sum the intervals per procedure name and run. Report the medians of six indexed runs.
Nested procedures outside this list can contribute to the totals. Do not add these times to the body pass.

| Procedure | Generated nodes | Iterations | Loop preparation, ms (1 / 16 threads) | Cache hits | Inference and binding, ms (1 / 16 threads) |
| --- | ---: | ---: | ---: | ---: | ---: |
| `describe` | 65,096 | 313 | 1.24 / 1.21 | 194 | 0.21 / 0.21 |
| `assign` | 58,559 | 252 | 1.09 / 1.09 | 59 | 0.10 / 0.10 |
| `global_names_differ` | 15,459 | 721 | 0.40 / 0.39 | 38 | 0.03 / 0.03 |
| `sorting_network_sort` | 0 | 0 | 0 / 0 | 1,862 | 1.68 / 1.53 |
| `pdq_sort_range` | 0 | 0 | 0 / 0 | 483 | 0.76 / 0.75 |

A transfer can now branch on a comparison of two elements. Replay checks the current comparator
and applies its call effects. The outer sorting network still infers the types of its generic calls.
Workers prepare only the leading loop. The checker consumed 656 prepared iterations in each indexed
16-thread build and none at one thread. Nested loops still use ordinary unrolling.

Each indexed candidate run reused 1,326 signature plans and 69 complete bodies.
Run the candidate, baseline, baseline and candidate in that order. Each run has six pairs per thread count.
Use the median of twelve indexed builds per version and thread count.

| Indexed Perf, median ms | 1 thread before / after | 16 threads before / after |
| --- | ---: | ---: |
| Rebuild the editor index separately | 260.51 / 261.42 | 258.45 / 261.97 |
| Body pass | 119.13 / 124.81 | 78.86 / 77.35 |
| All checks | 227.33 / 238.76 | 126.91 / 125.89 |
| Load, check and generate | 1465.56 / 1515.46 | 314.53 / 313.48 |
| Complete report | 1720.35 / 1778.46 | 587.98 / 587.37 |

The CLI has no previous index. Six balanced rounds gave these median wall times:

| CLI, median ms | 1 thread before / after | 16 threads before / after |
| --- | ---: | ---: |
| Text | 1486 / 1532.5 | 298 / 298.5 |
| FMDB | 1620.5 / 1623 | 312.5 / 312.5 |

All 96 measured Perf builds and 48 CLI builds matched their respective executable references.
All 26 JSON diagnostics matched at both thread counts across the two versions.

The single-thread difference reversed in a separate run with user-mode hardware counters.
Run the baseline, candidate, candidate and baseline on CPU 6. The median indexed check took
248.08 ms before and 228.29 ms after. Each complete runner executed 295.447 billion instructions
before and 295.462 to 295.464 billion after. Cycles ranged from 167.19 to 168.26 billion.
These timings do not establish a single-thread speedup. The counters cover the whole runner,
including fresh builds, cache setup, index construction and output comparisons.

### Repeated inference and nested compile-time loops

Compare 61da5f08 with the candidate on the same rename. A body can reuse the most recent eligible
generic inference in the current check. Each indexed run reused 2,235 calls at one thread and
2,231 at 16 threads. The checker still binds the arguments and applies the effects at each call.
At 16 threads, prepared iterations consumed per build increased from 656 to 1,374.
At one thread the coordinator still builds all iterations. The number of serial checks after
the worker waves remained 1,276 at 16 threads.

Each indexed candidate run reused 1,326 signature plans and 69 complete bodies.
Run the candidate, baseline, baseline and candidate in that order. Each run has six pairs per thread count.
Use the median of twelve indexed builds per version and thread count.

| Indexed Perf, median ms | 1 thread before / after | 16 threads before / after |
| --- | ---: | ---: |
| Rebuild the editor index separately | 261.65 / 260.64 | 261.41 / 259.17 |
| Body pass | 119.88 / 124.54 | 77.52 / 77.01 |
| All checks | 228.27 / 239.16 | 125.92 / 126.29 |
| Load, check and generate | 1460.69 / 1519.12 | 312.58 / 314.20 |
| Complete report | 1714.03 / 1783.13 | 587.30 / 588.59 |

The CLI has no previous index. Six balanced rounds gave these median wall times:

| CLI, median ms | 1 thread before / after | 16 threads before / after |
| --- | ---: | ---: |
| Text | 1532 / 1440.5 | 299.5 / 298.5 |
| FMDB | 1621 / 1528.5 | 312 / 314 |

All 96 measured Perf builds and 48 CLI builds matched their respective executable references.
All 26 JSON diagnostics matched at both thread counts across the two versions.

Repeat in the reverse version order with user-mode hardware counters for the whole runner.
At 16 threads, both versions took 126.19 ms for the median indexed check. The single-thread
difference reversed, from 239.90 to 228.09 ms in this run. Neither comparison establishes
a reduction in overall latency. The counters include setup, index builds, fresh and indexed
compilation, comparisons and output. Each row gives the mean of two runs per version.

| Threads | Billion instructions before / after | Billion cycles before / after |
| --- | ---: | ---: |
| 1 | 295.464 / 295.245 | 167.185 / 167.712 |
| 16 | 298.640 / 298.413 | 235.306 / 235.079 |

### Generic inference plans and calls without results

Compare 567c5844 with the candidate on the fixed compiler rename. In a separate instrumented build,
measure each deferred call to `check_single_proc_body` after the retry waves. Count changes in the
instance and file counts, including nested work. Each of six indexed builds at 16 threads gave:

| Sequential bodies | Count | Mean total per build, ms |
| --- | ---: | ---: |
| Created at least one instance | 592 | 42.90 |
| Added files without creating an instance | 343 | 15.54 |
| Added neither | 341 | 8.46 |

The candidate applied 407 inference plans across 121 of these bodies. All 1,276 still ran on the
coordinator. None replayed a complete body there. Across the entire check, ordinary body replay
increased from 68 to 72 at 16 threads and from 80 to 84 at one thread. At one thread the checker
applied 435 inference plans. The following measurements exclude the per-body instrumentation.

Each indexed candidate run reused 1,326 signature plans and 69 complete specialized bodies.
Run the candidate, baseline, baseline and candidate in that order. Each run has six pairs per thread count.
Use the median of twelve indexed builds per version and thread count.

| Indexed Perf, median ms | 1 thread before / after | 16 threads before / after |
| --- | ---: | ---: |
| Rebuild the editor index separately | 261.43 / 260.87 | 251.63 / 259.67 |
| Body pass | 119.26 / 124.07 | 77.32 / 76.84 |
| All checks | 228.38 / 239.62 | 126.22 / 126.03 |
| Load, check and generate | 1464.62 / 1522.78 | 314.91 / 316.42 |
| Complete report | 1719.22 / 1785.97 | 589.13 / 590.87 |

The CLI has no previous index. Six balanced rounds gave these median wall times:

| CLI, median ms | 1 thread before / after | 16 threads before / after |
| --- | ---: | ---: |
| Text | 1436 / 1530 | 300 / 300 |
| FMDB | 1625.5 / 1510.5 | 315 / 312.5 |

All 96 measured Perf builds and 48 CLI builds matched their respective executable references.
All 26 JSON diagnostics matched at both thread counts across the two versions.

Repeat in reverse order with user-mode hardware counters. The median body pass at 16 threads
changed from 77.48 to 77.01 ms. All checks changed from 126.87 to 126.18 ms. At one thread
the difference reversed: 238.65 to 228.04 ms. The full runner used 295.24–295.25 billion
instructions at one thread and 298.41–298.44 billion at 16 threads across both versions.
Neither the instruction counts nor the complete build times establish an overall gain.

### Inferred defaults and positional expansions

Compare 6f4dbc83 with the candidate on the fixed compiler rename. The earlier 58.44 ms
includes work in the callers. In separate instrumented runners at 16 threads, subtract nested
specializations and expansions from their parents. Time a specialization from the clone request
after the cache miss and constraints. Time an expansion from the template lookup. The clone
column measures coordinator work, including file creation. Signature time covers masked resolution.
The remaining time includes setup and argument binding. Each row gives the mean per indexed
build over six builds. The counters exclude the cost of printing each nested sample.

| Generated code | Count | Total ms before / after | Clone ms | Signature ms | Body ms |
| --- | ---: | ---: | ---: | ---: | ---: |
| Specializations | 2,462 | 26.955 / 26.635 | 1.711 / 1.658 | 2.134 / 2.043 | 18.497 / 18.405 |
| Expansions | 2,068 | 6.266 / 6.227 | 0.916 / 0.917 | 0.021 / 0.021 | 2.423 / 2.465 |

In the uninstrumented builds, specialization signature reuse increased from 1,326 to 2,257.
For 2,047 expansions the checker bound positional arguments from the current signature.
This does not require a previous index. Each call still has a private body. The checker replayed
69 specialized bodies and checked 1,276 ordinary bodies on the coordinator at 16 threads.

Run the candidate, baseline, baseline and candidate in that order. Each run has six pairs per thread count.
Use the median of twelve indexed builds per version and thread count.

| Indexed Perf, median ms | 1 thread before / after | 16 threads before / after |
| --- | ---: | ---: |
| Rebuild the editor index separately | 260.48 / 260.97 | 260.32 / 261.35 |
| Body pass | 119.01 / 124.41 | 76.86 / 76.69 |
| All checks | 227.93 / 238.97 | 125.76 / 125.17 |
| Load, check and generate | 1463.78 / 1521.02 | 315.46 / 314.29 |
| Complete report | 1717.50 / 1782.78 | 589.84 / 587.67 |

The CLI has no previous index. Six balanced rounds gave these median wall times:

| CLI, median ms | 1 thread before / after | 16 threads before / after |
| --- | ---: | ---: |
| Text | 1428.5 / 1531 | 299.5 / 298.5 |
| FMDB | 1621 / 1566 | 313 / 313.5 |

All 96 measured Perf builds and 48 CLI builds matched their respective executable references.
All 26 JSON diagnostics matched at both thread counts across the two versions.

Reverse the order and measure user-mode instructions and cycles for the whole runner.
At 16 threads the median indexed check changed from 126.06 to 126.10 ms and the complete report
from 589.04 to 588.77 ms. The single-thread check changed from 239.44 to 227.96 ms, reversing
the first result. Both versions executed 298.42–298.44 billion instructions at 16 threads.
These measurements do not establish an overall latency improvement.

### Slice returns and partial replay in specializations

Compare f442b1e9 with the candidate on the fixed compiler rename. The candidate reused
2,756 parameter reads and 7,375 direct field positions per indexed build at both thread counts.
These are partial operations. The checker still verifies the call target, conversions, layout,
allocation effects and diagnostics. The compiler corpus still replays 69 complete specializations.
The separate worker test replays a slice element return after changing the element type.
The allocation test moves a field, changes its type at the same position and supplies an invalid allocator.

Run the candidate, baseline, baseline and candidate in that order. Each run has six pairs per thread count.
Use the median of twelve indexed builds per version and thread count.

| Indexed Perf, median ms | 1 thread before / after | 16 threads before / after |
| --- | ---: | ---: |
| Rebuild the editor index separately | 260.60 / 261.51 | 261.78 / 266.65 |
| Body pass | 119.10 / 126.57 | 76.89 / 77.38 |
| All checks | 229.01 / 242.96 | 126.06 / 126.18 |
| Load, check and generate | 1468.37 / 1538.11 | 314.91 / 316.15 |
| Complete report | 1722.60 / 1800.23 | 588.88 / 589.47 |

The CLI has no previous index. Six balanced rounds gave these median wall times:

| CLI, median ms | 1 thread before / after | 16 threads before / after |
| --- | ---: | ---: |
| Text | 1482.5 / 1532.5 | 299 / 299 |
| FMDB | 1568.5 / 1520.5 | 313.5 / 314 |

All 96 measured Perf builds and 48 CLI builds matched their respective executable references.
All 26 JSON diagnostics matched at both thread counts across the two versions.

In the reverse order, the median indexed check changed from 239.63 to 229.08 ms at one thread
and from 126.23 to 125.96 ms at 16 threads. Both 16-thread builds took 316.32 ms for load,
check and generation. The 16-thread body pass took 77.03 and 77.39 ms respectively.
It cost 0.36 to 0.49 ms more in the two runs. The full runner used about 298.43 and 298.51
billion user instructions at 16 threads. The operation counts do not establish a speedup.
The index retains a four-byte position per node in a specialization that needs the table.

### Grouped checks for specialized bodies

Compare 1f0f7de6 with grouped validation on the fixed compiler rename. At both thread counts,
complete body replays rose from 69 to 86. The 17 additional bodies read an integer field or
return a slice from a pointer and a count. The checker resolves each field once per body.
It checks allocation calls normally and no longer stores a position for each syntax node.
At 16 threads, 1,276 bodies still needed a serial check after the parallel waves.

Run the candidate, baseline, baseline and candidate in that order. Each run has six pairs per thread count.
Use the median of twelve indexed builds per version and thread count.

| Indexed Perf, median ms | 1 thread before / after | 16 threads before / after |
| --- | ---: | ---: |
| Rebuild the editor index separately | 261.61 / 259.95 | 260.52 / 259.10 |
| Body pass | 119.42 / 124.24 | 77.16 / 76.56 |
| All checks | 229.01 / 238.45 | 125.61 / 124.87 |
| Load, check and generate | 1467.39 / 1524.17 | 315.32 / 314.28 |
| Complete report | 1720.36 / 1787.67 | 588.94 / 587.92 |

The CLI has no previous index. Six balanced rounds gave these median wall times:

| CLI, median ms | 1 thread before / after | 16 threads before / after |
| --- | ---: | ---: |
| Text | 1485 / 1535 | 299.5 / 297 |
| FMDB | 1521.5 / 1513 | 313.5 / 313.5 |

All 96 measured Perf builds and 48 CLI builds matched their respective executable references.
All 26 JSON diagnostics matched at both thread counts across the two versions.

With the order reversed, the 16-thread body pass fell from 77.41 to 76.78 ms.
All checks fell from 126.35 to 125.52 ms. Load, check and generation fell from 316.51 to 315.32 ms.
The full runner used about 298.52 and 298.41 billion user instructions respectively.
At one thread, all checks changed from 250.73 to 227.62 ms. The two orders disagree on the direction.
The CLI has no specialization replay. Its 16-thread FMDB build still took 16.5 ms longer than text.

### Parallel preparation of independent slice transfers

Compare 9ac4fee9 with the candidate on the fixed compiler rename. A separate instrumented
baseline run classified all 1,276 serial checks by changes in the file and instance counts:

| Serial bodies | Count |
| --- | ---: |
| Added an instance | 592 |
| Added files without an instance | 343 |
| Added neither | 341 |

Outside probes, 1,390 specialized bodies added no nested files. Of these, 1,154 also added
no types. These counts describe the run. They cannot establish independence for a future edit.
The worker binds reads and validates index slots for straight-line transfers only. The coordinator
checks the current signature and publishes types and locals in order. At 16 threads the workers
prepared 42 of the 86 complete replays. The 27 transfers with comparators and 17 projections
still ran on the coordinator. At one thread all 86 ran on the coordinator.

The initial wave deferred 1,454 bodies. The retry waves finished 186 instead of 178,
leaving 1,268 serial checks. The retry budget now counts only unresolved instance misses.

Run the candidate, baseline, baseline and candidate in that order. Each run has six pairs per thread count.
Use the median of twelve indexed builds per version and thread count.

| Indexed Perf, median ms | 1 thread before / after | 16 threads before / after |
| --- | ---: | ---: |
| Rebuild the editor index separately | 260.47 / 260.99 | 258.88 / 260.73 |
| Body pass | 118.73 / 126.35 | 76.47 / 76.51 |
| All checks | 227.44 / 241.78 | 124.71 / 125.48 |
| Load, check and generate | 1468.02 / 1523.17 | 314.38 / 315.92 |
| Complete report | 1720.60 / 1786.20 | 587.32 / 589.86 |

The CLI has no previous index. Six balanced rounds gave these median wall times:

| CLI, median ms | 1 thread before / after | 16 threads before / after |
| --- | ---: | ---: |
| Text | 1436.5 / 1429.5 | 300.5 / 299.5 |
| FMDB | 1624 / 1513 | 313 / 312.5 |

All 96 measured Perf builds and 48 CLI builds matched their respective executable references.
All 26 JSON diagnostics matched at both thread counts across the two versions.

In reverse order the indexed check went from 244.40 to 228.49 ms at one thread and
from 125.34 to 125.67 ms at 16 threads. The 16-thread body pass went from 76.73 to 76.76 ms.
The full runner used about 298.41 and 298.42 billion user instructions respectively.
The change reduced the serial count without a measurable speedup. At one thread the timing
differences reversed with the order. The CLI has no previous index for transfer preparation.

### Full worker checks for independent copy bodies

Compare bf4dfbe5 with the candidate on the fixed compiler rename. In a separate instrumented
baseline run, 1,390 specializations outside probes added no nested files. The following groups
partition the body checks. Times are the mean sums per build over six builds. They exclude
signature construction, parameter setup, cloning and caller checks.

| Added types | Added context call edges | Indirect context calls | Direct context use | Bodies | Total µs |
| --- | --- | --- | --- | ---: | ---: |
| No | Yes | No | No | 494 | 2526 |
| No | No | No | No | 310 | 650 |
| No | No | Yes | No | 263 | 1035 |
| Yes | Yes | No | No | 189 | 886 |
| No | Yes | Yes | No | 79 | 403 |
| Yes | No | No | No | 31 | 77 |
| Yes | No | Yes | No | 16 | 64 |
| No | Yes | No | Yes | 8 | 74 |

None added a symbol, a nested instance or a compile-time value. These observations cannot
prove independence after an edit. Workers check complete copy bodies with the current element
and private annotations. The coordinator accepts a result only for the matching signature and binding.
It interns the slice and relocates local references in call order. The worker test checks both slice
types and all five local references. A change from i32 to i64 rejects the previous prediction.

At 16 threads the coordinator accepted 114 full worker checks in addition to the 86 body replays.
At one thread it accepted no worker checks. There were still 1,268 serial callers at 16 threads.
The CLI has no previous index and does not use this path.

Run the candidate, baseline, baseline and candidate in that order. Each run has six pairs per thread count.
Use the median of twelve indexed builds per version and thread count.

| Indexed Perf, median ms | 1 thread before / after | 16 threads before / after |
| --- | ---: | ---: |
| Rebuild the editor index separately | 261.36 / 261.98 | 260.33 / 259.68 |
| Body pass | 119.23 / 124.87 | 76.29 / 76.38 |
| All checks | 228.72 / 239.83 | 124.60 / 125.28 |
| Load, check and generate | 1467.95 / 1527.19 | 314.50 / 315.70 |
| Complete report | 1720.52 / 1789.08 | 587.86 / 589.11 |

The CLI has no previous index. Six balanced rounds gave these median wall times:

| CLI, median ms | 1 thread before / after | 16 threads before / after |
| --- | ---: | ---: |
| Text | 1479 / 1488 | 300 / 299 |
| FMDB | 1622 / 1516.5 | 312.5 / 312.5 |

All 96 measured Perf builds and 48 CLI builds matched their respective executable references.
All 26 JSON diagnostics matched at both thread counts across the two versions.

In reverse order, the indexed check went from 240.64 to 228.39 ms at one thread and
from 125.44 to 125.28 ms at 16 threads. The 16-thread body pass went from 76.65 to 76.49 ms.
The two orders disagree on the direction of the timing change. The 1,390 bodies accounted
for about 5.7 ms in the instrumented run. Parallelizing those bodies alone cannot reach 50 ms.

### Contract dependencies of unchanged callers

Compare e6d3b6aa with the candidate on the fixed compiler rename. In six instrumented runs,
9,223 of 9,230 procedure symbols in source files belonged to unchanged files. All 1,268 serial
callers belonged to those files. Their full contract walk recorded 22,756 edges. Of these,
2,214 reached generated files and 25 had an unknown target. Another 12,403 reached a different
source file. None directly reached an edited source file. This observation does not rule out
changes to transitive dependencies, types, defaults or compile-time values.

The editor index already used the closed executable contract check. Frozen executable reports
now use the same roots. On this corpus, 59 roots entered the initial queue and the checker
reused 11 ordered call site lists. It resolves every target again. The test changes a target
to a blocking procedure and adds a blocking default in a separate case. Both paths give the
same diagnostics with and without the index. The serial caller count remains 1,268.

Run the candidate, baseline, baseline and candidate in that order. Each run has six pairs per thread count.
Use the median of twelve indexed builds per version and thread count.

| Indexed Perf, median ms | 1 thread before / after | 16 threads before / after |
| --- | ---: | ---: |
| Rebuild the editor index separately | 261.57 / 260.70 | 261.06 / 258.94 |
| Contracts | 46.73 / 1.16 | 14.07 / 1.28 |
| Body pass | 119.48 / 118.11 | 76.31 / 75.85 |
| All checks | 228.55 / 181.43 | 124.76 / 112.03 |
| Load, check and generate | 1468.85 / 1414.28 | 314.65 / 301.51 |
| Complete report | 1721.33 / 1664.43 | 587.78 / 570.59 |

The CLI has no previous index. Six balanced rounds gave these median wall times:

| CLI, median ms | 1 thread before / after | 16 threads before / after |
| --- | ---: | ---: |
| Text | 1535.5 / 1481 | 299 / 300 |
| FMDB | 1515.5 / 1567 | 312 / 312.5 |

All 96 measured Perf builds and 48 CLI builds matched their respective executable references.
All 26 JSON diagnostics matched at both thread counts across the two versions.

In reverse order the indexed check went from 228.58 to 181.30 ms at one thread and
from 125.39 to 112.19 ms at 16 threads. Contract checks took 1.14 and 1.28 ms respectively.
The change in contract roots accounts for most of the gain. The CLI still takes longer with FMDB at 16 threads.

The Perf executable changed from 11,548,696 to 11,446,296 bytes. An independent build
of e6d3b6aa with only the closed executable flag changed gave the candidate bytes:
`610dbcc07262c6b5cd5ab1e14c4e6a308aa6deba98f4001a26b3ae89e3c8267b`.
The candidate Perf executable rebuilt the original text corpus byte for byte.
Perf checks all bodies. The CLI selects bodies on demand. Compare each to its own reference.

### Generic call dependencies of serial callers

Compare abfb07ba with the candidate on the fixed compiler rename. In six instrumented runs,
787 of 1,268 serial callers entered generic procedure inference. These checks made 2,261
direct requests and 7,356 requests including nested work outside probes. Of these requests,
1,120 had a compile-time parameter and 20 used named arguments. Counts include repeated
checks of the same call. The parsed ranges contained 109,190 local identifier references,
58,783 selectors, 28,505 call expressions and 2,682 named type nodes.

The index separates parameter order from the argument mapping in each caller. At both
thread counts Perf reused declaration order 7,781 times and argument mappings 2,328 times
across the whole check. The checker still verifies the actual types, values and constraints.
There were still 1,268 serial callers. The three-file test compares fresh checks with
the parent and rebuilt indexes. A change to a third procedure can invalidate the type
of an argument even when the caller and generic declaration have the same source.

An initial version copied parameter names. The editor uses source addresses to identify
local declarations. Looking up the copies across files added about 17 ms per index.
Recording token numbers restored the original source addresses and lexical scope links.

Run the candidate, baseline, baseline and candidate in that order. Each run has six pairs per thread count.
Use the median of twelve indexed builds per version and thread count.

| Indexed Perf, median ms | 1 thread before / after | 16 threads before / after |
| --- | ---: | ---: |
| Rebuild the editor index separately | 260.19 / 261.79 | 259.34 / 259.90 |
| Body pass | 118.65 / 118.90 | 75.72 / 75.90 |
| All checks | 181.73 / 182.37 | 111.98 / 111.77 |
| Load, check and generate | 1416.19 / 1416.76 | 300.11 / 300.57 |
| Complete report | 1665.34 / 1665.87 | 569.08 / 569.64 |

The CLI has no previous index. Six balanced rounds gave these median wall times:

| CLI, median ms | 1 thread before / after | 16 threads before / after |
| --- | ---: | ---: |
| Text | 1451 / 1430 | 300 / 299.5 |
| FMDB | 1566.5 / 1619.5 | 313 / 313.5 |

All 96 measured Perf builds and 48 CLI builds matched their respective executable references.
All 26 JSON diagnostics matched at both thread counts across the two versions.

In reverse order the indexed check went from 181.50 to 181.41 ms at one thread and
from 111.98 to 112.15 ms at 16 threads. Neither order establishes a speedup.
At 16 threads the index took 260.05 / 260.73 ms in reverse order.
Mapping arguments alone does not remove any full body checks.

### Rejected replay of generic forwarding bodies

Compare ab400c24 with two experiments on the fixed compiler rename. Both replayed four
complete callers at each thread count. Each caller passed its parameters in order to one
generic procedure. The checker still had to materialize the instance, check its constraints
and record its effects. All 1,268 serial callers still reached the coordinator at 16 threads.

The first version passed the restored parameter types through generic inference and binding.
At 16 threads the median check took 111.68 / 112.31 ms. In reverse order it took
112.17 / 112.72 ms. The second version restored the callee and statement context and
left argument checks to the ordinary call path. The table covers the second version.

Run the candidate, baseline, baseline and candidate in that order. Each run has six pairs per thread count.
Use the median of twelve indexed builds per version and thread count.

| Indexed Perf, median ms | 1 thread before / after | 16 threads before / after |
| --- | ---: | ---: |
| Rebuild the editor index separately | 261.51 / 262.24 | 259.79 / 260.90 |
| Body pass | 118.13 / 124.36 | 75.86 / 76.29 |
| All checks | 181.22 / 190.57 | 111.95 / 111.96 |
| Load, check and generate | 1414.87 / 1480.72 | 300.37 / 300.15 |
| Complete report | 1663.82 / 1743.20 | 569.26 / 568.58 |

The CLI has no previous index. Six balanced rounds gave these median wall times:

| CLI, median ms | 1 thread before / after | 16 threads before / after |
| --- | ---: | ---: |
| Text | 1533.5 / 1534.5 | 300 / 300 |
| FMDB | 1618 / 1566 | 312.5 / 313 |

All 96 measured Perf builds and 48 CLI builds matched their respective executable references.
All 26 JSON diagnostics matched at both thread counts across the two versions.

In reverse order the second version took 182.60 / 204.20 ms at one thread and
113.20 / 113.51 ms at 16 threads. The one-thread runner executed about 286 billion
instructions in both versions. Its elapsed time varied from 34 to 41 seconds.
Neither experiment showed a reproducible speedup. Keep the ordinary path.
The regression in `tests/semantic_generic_arguments.fm` changes the result type of a
dependency used only inside the generic body. Both indexes must report the fresh diagnostic.

### Reuse template syntax and specialization signatures

Compare a479293a with the candidate on the fixed compiler rename. Both runners report
the arena allocation for rebuilding the index. The baseline compiler matches ab400c24
byte for byte. Build with the same release compiler, library and Nix environment.

Six instrumented checks at 16 threads each created 2,462 generic procedure instances.
Mean coordinator time per check was 18.49 ms for bodies, 2.11 ms for signatures and ABI,
1.38 ms for names and 1.11 ms for obtaining a copy and allocating its file.
Subtract nested procedure materialization and its logging from the enclosing body.
Worker preparation runs outside these intervals. The timings include clock overhead.

The rebuilt index reused 4,523 template trees and 2,257 signature plans.
These counts include reuse within the same check. Perf took 4,523 trees from that index
at both thread counts. The 16-thread check still sent 1,268 callers to the coordinator.
The index arena grew from 24,623,928 to 25,710,096 bytes. This excludes temporary storage.
The test releases the parent arena before using the rebuilt index. It checks two types
for one template and compares diagnostics after changing a dependency in another file.

Run the candidate, baseline, baseline and candidate in that order. Each run has six pairs per thread count.
Use the median of twelve indexed builds per version and thread count.

| Indexed Perf, median ms | 1 thread before / after | 16 threads before / after |
| --- | ---: | ---: |
| Rebuild the editor index separately | 261.22 / 257.90 | 250.48 / 256.80 |
| Body pass | 118.36 / 115.11 | 76.08 / 75.26 |
| All checks | 181.68 / 177.83 | 111.41 / 110.44 |
| Load, check and generate | 1414.37 / 1408.54 | 295.99 / 294.76 |
| Complete report | 1663.57 / 1658.02 | 564.19 / 564.66 |

The CLI has no previous index. Six balanced rounds gave these median wall times:

| CLI, median ms | 1 thread before / after | 16 threads before / after |
| --- | ---: | ---: |
| Text | 1430 / 1486 | 298 / 298.5 |
| FMDB | 1568.5 / 1573.5 | 311 / 312 |

All 96 measured Perf builds and 48 CLI builds matched their respective executable references.
All 26 JSON diagnostics matched at both thread counts across the two versions.

In reverse order, checks went from 181.77 to 178.63 ms at one thread and
111.41 to 110.85 ms at 16 threads. The complete 16-thread report took 565.37 / 566.66 ms.
The complete runner executed about 0.17% fewer user instructions at one thread and
0.23% fewer at 16 threads. The CLI still took longer with FMDB than with text.

The index always runs on one thread. To isolate it, add `-D INDEX_ONLY=true`
to the workspace runner. Pin it to core 6. Alternate six runs per version, with
six rebuilds in each run. Across 36 samples per version the median fell from
261.94 to 258.31 ms. The body pass took 125.08 / 121.96 ms. Median user instructions
per run, including setup, fell from 17.041 to 16.768 billion.

### Checked field comparisons in compile-time loops

On the fixed 615-file corpus, six instrumented checks of `a6d17fce` saw 2,736 conditions per check.
The 1,316 equalities took 0.60 ms to check and 0.82 ms to evaluate.
Caching previous booleans reused 884 results but added 116,728 bytes to the index.
We removed that cache. The checker now compares current operands directly in 1,188 conditions.
The index grew by eight bytes for the counter. Full specialization replays stayed at 86.
At 16 threads, 1,268 bodies still needed serial checks.

Run the candidate, baseline, baseline and candidate in that order. Each run has six pairs per thread count.
Use the median of twelve indexed builds per version and thread count.

| Indexed Perf, median ms | 1 thread before / after | 16 threads before / after |
| --- | ---: | ---: |
| Rebuild the editor index separately | 258.78 / 258.10 | 256.57 / 256.70 |
| Body pass | 116.05 / 115.58 | 75.66 / 75.69 |
| All checks | 179.16 / 178.69 | 111.50 / 111.42 |
| Load, check and generate | 1411.55 / 1414.41 | 298.79 / 300.52 |
| Complete report | 1660.63 / 1663.63 | 569.01 / 570.06 |

The CLI has no previous index. Six balanced rounds gave these median wall times:

| CLI, median ms | 1 thread before / after | 16 threads before / after |
| --- | ---: | ---: |
| Text | 1434 / 1480.5 | 299.5 / 299 |
| FMDB | 1628 / 1567 | 313.5 / 312 |

All 96 measured Perf builds and 48 CLI builds matched their respective executable references.
All 26 JSON diagnostics matched at both thread counts across the two versions.

In reverse order, checks took 178.95 / 178.63 ms at one thread and 112.03 / 111.44 ms at 16 threads.
The complete report at 16 threads took 571.05 / 568.52 ms. Its change reversed sign between runs.
Across 36 isolated index rebuilds per version, the median changed from 258.31 to 258.23 ms.
The median instruction count per six-rebuild run fell from 16.768 to 16.743 billion.
These measurements show no consistent gain for the complete build.

### Reserve array argument flags before parallel checking

Six instrumented checks of `57f033b3` on the same corpus spent 63.85 ms per check in 1,268 serial bodies.
Group each body by the first worker stop. Times include the entire serial check and nested work.

| First stop | Bodies | Mean total per check, ms |
| --- | ---: | ---: |
| Missing procedure instance | 701 | 37.63 |
| Missing type instance | 10 | 1.37 |
| Macro expansion | 348 | 16.03 |
| Array argument flags | 75 | 3.67 |
| Other | 134 | 5.15 |

A prior file flag lets the coordinator reserve empty storage before workers start.
Each worker computes the current conversions. Other operations can still stop the same worker.
First-wave deferrals fell from 1,454 to 1,395. Successful retries fell from 186 to 161.
Serial checks fell from 1,268 to 1,234. The index occupied 25,710,104 bytes in both versions.

Run the candidate, baseline, baseline and candidate in that order. Each run has six pairs per thread count.
Use the median of twelve indexed builds per version and thread count.

| Indexed Perf, median ms | 1 thread before / after | 16 threads before / after |
| --- | ---: | ---: |
| Rebuild the editor index separately | 258.52 / 257.89 | 256.42 / 256.78 |
| Body pass | 115.55 / 120.27 | 75.60 / 73.39 |
| All checks | 178.80 / 186.86 | 111.90 / 109.24 |
| Load, check and generate | 1413.63 / 1463.70 | 300.83 / 297.18 |
| Complete report | 1663.23 / 1720.61 | 570.31 / 566.15 |

The CLI has no previous index. Six balanced rounds gave these median wall times:

| CLI, median ms | 1 thread before / after | 16 threads before / after |
| --- | ---: | ---: |
| Text | 1482.5 / 1534.5 | 300 / 298.5 |
| FMDB | 1621 / 1568 | 313 / 313.5 |

All 96 measured Perf builds and 48 CLI builds matched their respective executable references.
All 26 JSON diagnostics matched at both thread counts across the two versions.

In reverse order, the 16-thread body pass took 75.88 / 73.65 ms and checks took 111.84 / 109.62 ms.
Compilation took 299.99 / 297.43 ms and the report took 569.06 / 566.16 ms.
At one thread the reservation is off. The first run's slowdown did not repeat.
Checks took 178.92 / 178.63 ms and compilation took 1,414.84 / 1,412.20 ms in reverse order.
Both one-thread runners retired about 285.398 billion user instructions per run.

### Schedule generic instances and expansions from the previous index

Compare with `9c9a0dc8` on the fixed 615-file corpus. The new index uses 25,839,160 bytes,
up 129,056 bytes. At 16 threads, 935 bodies went directly to the serial check.
They previously created a generic instance or a generated file. Each still runs the current checker.

The first version closed a range as soon as 24 retries were ready. It completed 175 retries.
The first wave fell from 8.92 to 8.08 ms, but retry waves rose from 1.55 to 2.30 ms.
Keeping ready callers together until two misses per thread remain unresolved gave these results:

| Indexed checks, 16 threads | Before | After |
| --- | ---: | ---: |
| First wave, median ms | 8.92 | 8.06 |
| Retry waves, median ms | 1.55 | 1.69 |
| Retry attempts | 234–235 | 216 |
| Successful retries | 161 | 190 |
| Serial bodies | 1,234 | 1,205 |

Run the candidate, baseline, baseline and candidate in that order. Each run has six pairs per thread count.
Use the median of twelve indexed builds per version and thread count.

| Indexed Perf, median ms | 1 thread before / after | 16 threads before / after |
| --- | ---: | ---: |
| Rebuild the editor index separately | 258.29 / 257.88 | 258.04 / 256.45 |
| Body pass | 115.48 / 115.34 | 73.59 / 72.69 |
| All checks | 178.83 / 178.61 | 109.56 / 108.36 |
| Load, check and generate | 1412.24 / 1410.57 | 298.01 / 296.15 |
| Complete report | 1660.79 / 1659.17 | 566.66 / 564.81 |

The CLI has no previous index. Six balanced rounds gave these median wall times:

| CLI, median ms | 1 thread before / after | 16 threads before / after |
| --- | ---: | ---: |
| Text | 1485.5 / 1483 | 299 / 300 |
| FMDB | 1570.5 / 1521 | 312.5 / 312.5 |

All 96 measured Perf builds and 48 CLI builds matched their respective executable references.
All 26 JSON diagnostics matched at both thread counts across the two versions.

In reverse order, checks took 179.01 / 178.55 ms at one thread and 109.65 / 108.87 ms at 16 threads.
At 16 threads, the body pass took 73.71 / 72.85 ms and compilation took 298.46 / 297.21 ms.
The complete report took 567.61 / 566.19 ms. The runner retired 288.124 / 287.793 billion user instructions.
The CLI has no scheduling hints. The 16-thread FMDB median remained 12.5 ms above text.

### Prepare private files for generic instances and expansions

Compare with `8009405f` on the fixed 615-file corpus. Six instrumented checks at 16 threads
observed 2,462 generic procedure instances and 2,068 expansions per check.
Subtract nested calls and their logging from each measured interval. These times include timer overhead.

| Coordinator work, mean ms per check | Before | After |
| --- | ---: | ---: |
| Generic instance file | 1.224 | 0.645 |
| Generic name | 1.458 | 1.628 |
| Signature and ABI | 2.245 | 2.304 |
| Specialized body | 18.072 | 18.424 |
| Expansion file | 0.778 | 0.398 |
| Save caller bindings | 0.332 | 0.241 |
| Prepare argument scope | 0.664 | 0.412 |
| Expansion body | 2.773 | 2.651 |

Workers prepared 4,526 private files. The coordinator still published each file in request order.
There were 1,205 serial body checks and 86 full specialization replays. The index occupied 25,839,160 bytes in both versions.
A separate contiguous header array raised the first wave from 8.07 to 8.58 ms without improving the complete report.
We kept headers with their worker allocations.

Run the candidate, baseline, baseline and candidate in that order. Each run has six pairs per thread count.
Use the median of twelve indexed builds per version and thread count.

| Indexed Perf, median ms | 1 thread before / after | 16 threads before / after |
| --- | ---: | ---: |
| Rebuild the editor index separately | 257.90 / 256.56 | 256.27 / 256.14 |
| Body pass | 115.52 / 119.89 | 72.62 / 71.66 |
| All checks | 178.90 / 186.05 | 108.33 / 107.56 |
| Load, check and generate | 1410.20 / 1465.26 | 296.35 / 295.38 |
| Complete report | 1659.06 / 1724.81 | 565.09 / 566.14 |

The CLI has no previous index. Six balanced rounds gave these median wall times:

| CLI, median ms | 1 thread before / after | 16 threads before / after |
| --- | ---: | ---: |
| Text | 1535 / 1537.5 | 299.5 / 296 |
| FMDB | 1624.5 / 1578 | 313.5 / 313 |

All 96 measured Perf builds and 48 CLI builds matched their respective executable references.
All 26 JSON diagnostics matched at both thread counts across the two versions.

In reverse order, checks took 179.36 / 177.84 ms at one thread and 108.93 / 107.79 ms at 16 threads.
At 16 threads, compilation took 297.80 / 296.93 ms. The report took 566.41 / 567.36 ms.
The check improved in both 16-thread runs. The complete report cost about one extra millisecond.
The one-thread slowdown in the first indexed run did not repeat in reverse order.
In 48 additional CLI builds with hardware counters, one-thread instruction counts changed by less than 0.01%.
All 48 images matched the CLI reference. The uninstrumented 16-thread FMDB median remained 17 ms above text.

### Check independent generic slice loops on workers

Compare with `f00c5dbc` on the same 615 files. With an index and 16 threads, workers checked 77 loop bodies per compilation.
They also checked 114 pointer copies. The coordinator replayed 86 complete specializations.
The number of outer bodies checked in order remained 1,205. A loop inside a specialization does not count as an outer body.

Separate prediction fields added 54,272 bytes to the index. They increased check time by 0.33 and 0.32 ms in opposite orders.
Sharing the prediction and result between copies and loops reduced the index increase to 8 bytes (25,839,168 bytes total).

Run the candidate, baseline, baseline and candidate in that order. Each run has six pairs per thread count.
Use the median of twelve indexed builds per version and thread count.

| Indexed Perf, median ms | 1 thread before / after | 16 threads before / after |
| --- | ---: | ---: |
| Rebuild the editor index separately | 256.82 / 257.31 | 254.69 / 256.05 |
| Body pass | 114.66 / 114.78 | 71.40 / 71.46 |
| All checks | 177.92 / 178.04 | 107.40 / 107.25 |
| Load, check and generate | 1410.09 / 1410.05 | 295.36 / 295.16 |
| Complete report | 1661.91 / 1659.80 | 566.33 / 564.75 |

The CLI has no previous index. Six balanced rounds gave these median wall times:

| CLI, median ms | 1 thread before / after | 16 threads before / after |
| --- | ---: | ---: |
| Text | 1538 / 1432.5 | 299 / 299 |
| FMDB | 1574 / 1574.5 | 312.5 / 311.5 |

All 96 measured Perf builds and 48 CLI builds matched their respective executable references.
All 26 JSON diagnostics matched at both thread counts across the two versions.

In reverse order, checks took 178.06 / 178.65 ms at one thread and 107.44 / 107.54 ms at 16 threads.
At 16 threads, compilation took 296.47 / 296.19 ms and the report took 567.12 / 565.90 ms.
All 96 additional Perf images matched the reference. The report improved in both 16-thread runs.
The semantic check showed no repeatable speedup. At one thread, the editor index took 0.49 and 0.74 ms longer to rebuild.
The CLI has no template predictions. Its one-thread times varied between runs. At 16 threads FMDB took 12.5 ms longer than text.

### Dependencies of serial procedure bodies

Profile six indexed checks at 16 threads on `1ec44a49` with the fixed 615-file corpus.
Time each serial call to `check_single_proc_body`, including nested work. Print records outside the timed interval.
Record each body’s initial instance count and the highest pre-existing instance ordinal read by a successful cache lookup.
Count each body once. The means include instrumentation overhead.

| Changes during the check | Bodies per check | Mean ms per check |
| --- | ---: | ---: |
| Generic instances without expansions | 564 | 36.526 |
| Expansions without generic instances | 341 | 14.096 |
| Both | 28 | 4.431 |
| Other generated files | 2 | 0.841 |
| New symbols without files or instances | 16 | 0.478 |
| None of the above | 254 | 5.544 |

The first serial body started with 142 instances. Of 341 expansion callers, 306 met all four conditions:
no new types, no new symbols, one file per expansion and no lookup of an instance from an earlier serial body.
These 306 callers accounted for 1,555 expansions and 11.260 ms per check.
The largest group used only `ir_resolve` and `ir_operand` (121 callers, 4.34 ms).
The instrumented executable matched the Perf reference.

The same lookup filter left 318 generic producers, including 17 that also expanded calls.
All 318 created types. A lookup trace alone cannot establish that their type allocations are independent.

### Check expansion callers on workers

Compare with `1ec44a49` on the same corpus. Workers checked 284 callers and 1,348 expansions per indexed build at 16 threads.
The serial body count fell from 1,205 to 921. Both versions completed 190 retries.
The first wave took 8.17 / 9.41 ms. Workers cloned expansion files on demand, leaving 2,962 copies in the template queue.
The index grew from 25,839,168 to 26,032,760 bytes. The one-thread check used no worker expansions.

Run the candidate, baseline, baseline and candidate in that order. Each run has six pairs per thread count.
Use the median of twelve indexed builds per version and thread count.

| Indexed Perf, median ms | 1 thread before / after | 16 threads before / after |
| --- | ---: | ---: |
| Rebuild the editor index separately | 257.60 / 257.59 | 255.68 / 257.99 |
| Body pass | 114.78 / 119.22 | 71.37 / 63.54 |
| All checks | 178.17 / 185.27 | 107.05 / 98.94 |
| Load, check and generate | 1409.83 / 1461.82 | 296.09 / 288.03 |
| Complete report | 1659.62 / 1721.12 | 565.80 / 559.03 |

The CLI has no previous index. Six balanced rounds gave these median wall times:

| CLI, median ms | 1 thread before / after | 16 threads before / after |
| --- | ---: | ---: |
| Text | 1534.5 / 1530.5 | 298 / 298.5 |
| FMDB | 1592.5 / 1565.5 | 310.5 / 312.5 |

All 96 measured Perf builds and 48 CLI builds matched their respective executable references.
All 26 JSON diagnostics matched at both thread counts across the two versions.

Discard the initial CLI series because the baseline executable was a debug build.
The table uses the verified release baseline. Rebuilding the candidate and both Perf runners with that baseline reproduced their bytes.

In reverse order, checks took 178.62 / 177.47 ms at one thread and 107.68 / 99.46 ms at 16 threads.
At 16 threads, compilation took 295.74 / 288.15 ms and the report took 565.65 / 559.51 ms.
All 96 additional Perf images matched the reference. The one-thread slowdown did not repeat.
The two 16-thread runs saved 8.11 and 8.22 ms in the check. The CLI still took 14 ms longer with FMDB than with text.

### Type dependencies of generic producers

Profile six indexed checks at 16 threads on `82af0bfa`. All six identified the same 318 producers as the previous cache lookup trace.
For each producer, record the type count at the start of serial publication and immediately before the producer runs.
Check for references into that interval in new fields, element types, index types, generic keys and node annotations.
Include the caller and all files created by the producer. Print the records after timing each body.

| First matching condition | Producers | Mean ms per check |
| --- | ---: | ---: |
| References a type from an earlier publication | 76 | 6.480 |
| Creates expansions | 13 | 1.366 |
| Creates only procedure and tuple types | 106 | 2.796 |
| Creates other types too | 123 | 10.673 |

Times include the whole caller and nested work. They do not measure signature creation alone.
The trace guides scheduling. It cannot prove independence from lookups, layout changes or type interning.
The instrumented build matched the Perf executable reference.

A first version predicted each specialization's type arguments and field types separately.
Workers built 339 signatures and their mangled names per indexed check.
Predictions increased the index by 266,400 bytes. At 16 threads, checks rose from 99.34 to 100.08 ms.
In reverse order they rose from 99.51 to 100.08 ms. Both series produced identical executable bytes.
We discarded this design.

A second version prepared field names, flags and default markers once per template.
It used those fields in 2,081 signatures per check. The index grew by 8 bytes.
Checks at 16 threads rose from 99.24 to 99.93 ms and from 99.95 to 100.08 ms in reverse order.
At one thread they rose from 177.77 to 178.72 ms and from 177.97 to 178.45 ms.
The 16-thread report took 558.90 / 558.11 ms and 560.36 / 558.34 ms.
The CLI took 297.5 / 298.5 ms for text and 312.5 / 312 ms for FMDB at 16 threads.
All 240 measured images matched their references. All 26 diagnostics matched at both thread counts.
We removed the extra constructor path. The regression keeps the checks for field order, defaults and tuple layout.

We also removed the separate checker path for generic slice loops from `1ec44a49`.
It required a second set of syntax and effect checks for 77 loops without a repeatable reduction in semantic check time.
The tests still cover changing the comparator, the element type and the number of locals.

### Moving a procedure between compiler modules

Freeze `src/driver` on Linux amd64 with `--release --portable --database`. Use a separate copy for each trial.
Move `linux_soname_valid` from `commands/link_linux.fm` after `advise_huge_pages` in `checker/program_linux.fm`.
Use `source edit --in-place` with a description, the original digest and the snapshot from `source show`.
Time the complete command with GNU time. The three runs took 1.09, 1.08 and 1.08 seconds.
Median peak RSS was 360,704 KiB. Publication added 39,465 bytes to the 15,905,901-byte database.

Reopen the database. The declaration retained ID `837518623142` and its caller used `checker.linux_soname_valid`.
Build the database with 16 threads and use that compiler to build the same database with one thread.
Export the source and build `src/driver` from the export root with the exported collections.
Use `--release --cache never` each time. All three images matched byte for byte (11,476,280 bytes each).

## Unicode throughput

The tool measures its own copy of the standard library. Build both variants with the same compiler:

```sh
./build/formula build tools/formulatool/src --release -o build/formulatool
./build/formula build tools/formulatool/src --release --no-simd -o build/formulatool-no-auto
./build/formulatool bench-utf
./build/formulatool-no-auto bench-utf
```

The `--no-simd` option disables automatic vectorization. Explicit vectors remain available on amd64.
Compare the same operation on the same input. Each UTF-16 unit counts as two input bytes.
For malformed input, validation counts the valid prefix before the final invalid byte.
The benchmark checks the results before timing and reuses the output buffers.

## The programs in four languages

| Program | Work | What it measures | Result |
|---|---|---|---|
| `sort` | Sorts 5,000,000 random `u32` with a quicksort: the median of three as pivot, an insertion sort below 16 elements, recursion into the smaller part only | Branches that the processor cannot predict, loads and stores | A checksum of the sorted array |
| `nbody` | The n-body simulation: the Sun and the four giant planets, 5,000,000 steps of 0.01, in `f64` | Float registers, square roots and divisions | The energy, with 12 decimals |
| `matmul` | The product of two random 512x512 matrices of `f64`, in the order i-k-j, which reads and writes by rows | A loop of loads, products and stores | The sum of the product. The elements are integers from 0 to 15, so the sum is exact in each order of additions |
| `hash` | A hash table with open addressing and linear probing: 2,000,000 random keys in 4,194,304 slots, then 4,000,000 lookups, half of them misses | Products and loads at random places | The sum of the values found and the count of misses |
| `nqueens` | Counts the placements of 14 queens with a depth-first search: one call for each row, the taken columns and diagonals as bit masks | Recursion: about 27,000,000 small calls | The count of placements |
| `trees` | Binary trees of depth 4 to 16 built, walked and freed, and one tree that lives to the end | Allocation and recursion | The sum of the node counts |
| `fannkuch` | The pancake flips of each of the 3,628,800 permutations of 10 elements | Small integer arrays: reversals, rotations and copies | A checksum of the flips and the greatest count |
| `spectral` | The spectral norm of a 2000x2000 matrix whose elements a procedure computes, by 10 steps of the power method | A call and a float division for each element | The norm, with 12 decimals |
| `mandelbrot` | The Mandelbrot set on a 1600x1600 grid, 50 steps, 8 points in a byte | A short float loop with an early exit | A checksum of the bytes |
| `sha256` | SHA-256 of 64 MiB of random bytes | Rotations, shifts and additions of 32 bits, with 8 values live in registers | The digest in hex |
| `words` | A tokenizer over 32 MiB of generated text (words from a vocabulary of 1024): the lines, the words, the FNV-1a hash of each word; then the count of a pattern of 4 bytes | A loop over bytes with a state, and a search | The four counts |
| `knucleotide` | Counts the substrings of length 1, 2, 3, 4, 6, 12 and 18 of 2,000,000 random bases, in hash tables with string keys | Hashes over bytes, and the comparison of keys | The counts of different keys, the greatest counts, and the counts of two fixed keys |
| `bfs` | Breadth-first search on a 2048x2048 grid with 30% walls, from each of the four corners | A queue, and loads near each other in memory | The count of cells reached and the sum of their distances |
| `interp` | An interpreter of a register machine with 10 operations: a loop that switches on the operation of each instruction. The program sums the lengths of the Collatz sequences of 1 to 300,000 | The dispatch of a `switch` in a hot loop | The sum |
| `lz` | LZ77 matching over 32 MiB of generated text: a hash of 4 bytes finds the last place with the same hash in a window of 64 KiB, and a match of 4 to 255 bytes gives a pair (distance, length) | Unaligned loads, byte comparisons and a table of places | The counts of literals and matches, and a checksum of the tokens |

## The adversarial compiler gauntlet (formula and C)

| Program | Work | What it measures |
|---|---|---|
| `regpressure` | 24 simultaneous live `u64` accumulators across 1,500,000 × 8 ARX steps with non-inlined 6-arg calls | Spilling, live-range splitting, coalescing, caller-saved preservation |
| `sroa_alias` | 65,536 records holding `<=16B` (`Pair`) and `>16B` (`Block`) value structs across 180 passes with aliasing pointer updates | SROA, copy/load forwarding, alias analysis |
| `cfg_dfa` | 16-state dense `switch` DFA over 24,000,000 tokens with multi-exit inner loops and `bit_set` dispatch | Jump tables, phi lowering, block layout |
| `bitpack` | 4,000,000 unsigned LEB128 varints and 21-bit packed stream with `byte_swap`, `count_ones`, `count_leading_zeros`, `count_trailing_zeros`, and rotates | Bit-twiddling instruction selection (`bswap`/`bsf`/`bsr`) and carry chains |
| `simd_scan` | 32 MiB × 4 `#simd[16]u8` delimiter byte scans (`==`, `bits`, `card`) plus 4M × 8 `for #simd` array transform and `#reduce(+)` | SSE2 vector codegen (`pcmpeqb`/`pmovmskb`) vs `clang` auto-vectorization |
| `json_scan` | Zero-copy tokenizer over 80,000 generated JSON records × 4 passes with escaped strings and signed decimal numbers | Bounds-check elimination and branch layout |
| `chacha20` | RFC 8439 ChaCha20 16-register ARX quarter-round cipher over 64 MiB | Exact 16-register pressure, 32-bit rotates, inlining |
| `ecs_soa` | 65,536 Structure-of-Arrays physics entities × 160 ticks with generational handle indirection and pairwise repulsion | Induction variables, LICM, bounds checks |
| `expr_vm` | Tagged `union` (`i64`, `f64`, `bool`) bytecode VM with 16-opcode dense `switch` dispatch and value stack over 800,000 loop iterations | Tagged union layout, switch jump tables, hot loop regalloc |
| `ray_bvh` | 350,000 3D rays traced through a 16,383-node AABB BVH in `f64` | Branchless FP min/max (`minsd`/`maxsd`), if-conversion, FP register pressure |
| `graph_dijkstra` | Binary min-heap Dijkstra shortest paths from 8 sources on a 65,536-vertex, 524,288-edge CSR graph | Nested indexing and heap sift-down branches |
| `bigint_mul` | 8,000 rounds of 64×64-limb (4096-bit) schoolbook big-integer multiplication and carry fold using `u128` | 128-bit `mul`/carry chains |

## The data-oriented constructs (formula and C)

| Program | Work | What it measures |
|---|---|---|
| `aosoa_particles` | 131,072 particles in `#aosoa[8]` tiles and `#soa` arrays, with `@(hot)` and `@(cold)` fields, integrated over 180 steps with `#simd[auto]` | The use of cache lines, and the width of the vectors |
| `bitfield_packet` | 262,144 packets of 24 bytes with a `bit_field u64` and big-endian `u16be`, `u32be` and `u64be` fields, parsed and packed 16 times | Shifts, masks, sign extension and `bswap` |
| `rel_tree_walk` | 1,500,000 queries in a tree of 262,144 nodes of 16 bytes linked by `#rel(i32)` relative pointers | The cache footprint of 32-bit relative pointers, and the code of their dereference |
| `slice_simd_saxpy` | Element-wise operators on `[]f32` and `[]i32` slices of 262,151 elements, 160 passes each | Vector throughput and scalar tails |
| `threaded_vm` | A bytecode interpreter of 16 operations with `#threaded switch`, `continue switch`, `#unlikely` and `@(cold)`, over 1,200,000 iterations | Indirect branches and threaded dispatch |

Each folder holds `<name>.fm` with its `build.fm`, `<name>.c`, and for the fifteen programs in four languages `<name>.rs` and `<name>.odin`. The programs of formula share `support/`: the generator, the memory, an arena and the line of the result.

## The rules

- **The same algorithm and the same input.** Each input comes from one linear congruential generator of 64 bits with the seed 42, in the program: no program reads a file. The sorts and the hash tables are written in each program, not taken from a standard library, so the bench compares the code generators and not the libraries.
- **Idiomatic code, written for speed.** Each program uses the normal forms of its language: slices and iterators in Rust, `make`, `[dynamic]` and `fmt` in Odin, `malloc` and `printf` in C. The hot loops of Odin and formula use `#no_bounds_check`; the Rust programs keep their bounds checks, and their iterators let the compiler remove most of them.
- **The memory of `trees`** is the normal allocator of each language: `malloc` and `free` for each node in C; a `Box` for each node in Rust, which is `malloc` and `free` of the C library; a growing arena of `core:mem/virtual` in Odin, freed at once with `arena_free_all`; the arena of `support/` in formula, reset at once. So the column of C and Rust holds the cost of `malloc`, and the columns of Odin and formula do not.
- **No input or output in the timed work.** Each program computes, then prints one line. The cost is the cost of the whole process, with its start and the generation of its input.
- **The optimised build of each language, for the x86-64 baseline**: `clang -O2 -march=x86-64`, `rustc --edition 2021 -C opt-level=3 -C target-cpu=x86-64`, `odin build -o:speed -microarch:x86-64`, and `formula build --release` with the self-hosted compiler `build/formula`. No language gets AVX or FMA, so each float result has the same bits.
- **The same result.** The result is the first line of the standard output. Two results are equal field by field: a field with a `.` is a float, equal to 9 significant digits; another field is equal byte for byte. `bench` stops when a language, or a later run, gives another result.
- **The least cost of N runs**: a loaded host adds cost to a run, never removes it. The runs of the languages alternate, so a change of the load touches each language.
- **A fixed start for each run.** Each run is `setarch -R env -i BENCH_STACK_OFFSET=<k bytes> <program>`: no address randomization, an empty environment, and one variable of 16 × (run index mod 64) bytes. The size of the environment sets the alignment of the stack, which moved `nbody` in C by up to 39% with the same instructions. The start of each run then depends on the run index only, the same on each host and in each worktree, and the least of N runs is the cost at the best of N positions of the stack. Under `--cycles`, perf counts the program alone; in wall time, `setarch` and `env` add about 1 ms to each run.
- **Wall time, or user cycles and instructions.** `perf stat` counts the cycles and instructions of the processor in user mode, so the kernel and the other processes of a loaded host add none. A process on the other hardware thread of the same core still slows a run. The count of instructions does not depend on the load.

## The published numbers

[`results.tsv`](results.tsv) holds the published numbers: one run of `nix develop .#bench -c ./build/formulatool bench --cycles --publish` on the machine of [../src/md/infrastructure/speed_budget.md](../src/md/infrastructure/speed_budget.md). Its first lines give the commit, the date, the machine, the kernel, the runs, the processor and the version of each compiler. `formulatool site` makes the table of the [benchmarks page](https://formula.modus.systems/benchmarks/) and the ratio of the home page from this file, and stops when a folder of `benchmarks/` has no row. The same run updates the generated summary in the root README. Run from a clean Git revision with a compiler built from that revision. `bench --compare benchmarks/results.tsv build/bench/results.tsv` compares a new run with them.

## A footnote

A benchmark of languages measures programs, not languages: another program in the same language, or another version of a compiler, gives other numbers.
