# Splitting the interval of an evicted value

Status: **designed on 2026-12-11, in the night mode of the owner; step 1 measured and step 2 built the same day ("The split as built"). Step 3, one rule of eviction, is refused by the measure of step 1.** The entry of `ROADMAP.md` named the problem: a value has one location for its whole life, so the allocator evicts a value used everywhere for a short value of a loop, and release scans twice to keep the better of two rules of eviction ([compiler_architecture.md](compiler_architecture.md), "In release, the scan runs a second time").

## The constraint that decides the design

The selection of amd64 reads one location for each value: `alloc.value_reg[v]` or `alloc.value_slot[v]`, about 100 times in `src/backend/amd64/select.fm`, and so do the verifier (`backend.allocation_verify`) and the printer of `formula ir`. The splitting of Wimmer and Franz (2010) gives each part of an interval its own location, so each of these readers asks for the location of a value at an instruction, and the selection writes the moves between the parts and on each edge where the locations differ. That changes each reader at once.

## Decision: split the value in the IR, not the interval

The split is a new value in the IR, so each value keeps one location and no reader changes: a `Store` of the value to a slot of its own at the end of the preheader of the loop, and a `Load` of a new value that the uses after the loop take. Inside the loop the value is in memory; outside it, in its register.

Refused: the parts of an interval in the allocator (Wimmer and Franz), which changes each reader of a location; a split before the first scan, from an estimate of the pressure of each loop, which splits values that the scan would have kept in registers.

## The measure of step 1 (2026-12-11)

A build of the allocator that prints each eviction of the scan by density, over a release build of `src/driver` and of `benchmarks/`:

- `src/driver`: 1,773 procedures evict. The scan evicts a value heavier than the new one 3,577 times, in 1,070 procedures: these are the cases where the two rules differ. Only 194 of them (5%) happen in a loop that the evicted value passes through; in `check_stmt`, 2 of 54.
- The scan evicts a value that passes through the loop of the eviction 4,509 times, in 1,031 procedures: 138 M of the 596 M of spilled weight (23%). In `nqueens:main`, 811 M of 1,944 M. Such a value goes to the frame for its whole life, where a split costs a store before the loop and a load after it.

So a split around a loop does not remove the shape of `check_stmt`, and step 3 is not reachable this way: release keeps its two scans. The split targets the second kind of eviction.

## The split as built (`src/backend/register_allocate.fm`)

1. **The scan by density records each value that it evicts at a place inside a nested loop that the value passes through** (`split_values`), with these loops and its weight, when the value is an `Integer_64`, a `Float_64` or a `Float_32` and its weight passes a bound that the test of weight below cannot pass under. Release only: a debug build keeps one scan and no split.
2. **`ra_split_evicted` splits a candidate around the outermost of these loops that fits.** The loop has one predecessor outside it, which ends with a jump, and one exit block whose predecessors are all in the loop (`ra_split_loop_shape`, found once for each loop). The definition dominates the preheader and is outside the loop. No use is in the loop. The exit dominates at least one use. After the rewrite, the value is not live at the header: a walk back from each use that keeps the value, and from the store, stops at the definition and must not meet the header. The accesses that the eviction sends to the frame, the definition and each use at its place, weigh more than twice the store and the load.
3. **The load goes in the nearest block that dominates each use that takes it**, before the first of these uses there, and no deeper in loops than the exit. Only the preheader writes the slot, and every path to such a use passes the preheader after the definition, so any place that the exit dominates reads the current value.
4. **The allocation then runs again** with no split (`register_allocate_scan`, `again`): the second allocation skips `split_call_free_loop_exits`.
5. **A split whose load the second allocation sends to the frame is undone**: the store and the load become `Nop`, the load is replaced by the value, and a third allocation runs. Such a load copies the value from one place of the frame to another, after a store that the eviction did not need.

The loops that a candidate can take come first, with no walk of the instructions: most candidates have none. The uses then come from one walk, chained for each candidate.

## Refused on the way, with their measures

- **Splits around an outermost loop.** They save a few accesses for each call of the procedure, where around a nested loop they save them in each outer round, and each split procedure is allocated again. With them, a release build of `src/driver` cost +1.59% (176 procedures allocated again), `sha256` ran 1.76% fewer instructions and `aosoa_particles` 0.13% fewer, and `bitpack` (+0.57%), `rel_tree_walk` (+0.23%) and `sort` (+0.18%) lost. They come back with the update of the intervals in place of the second allocation ("What remains").
- **The load at the start of the exit.** In `regpressure` the exit block holds 24 phis and the only use is two blocks later, so the second scan sent the load to the frame: +1.30% instructions.
- **`split_call_free_loop_exits` in the second allocation.** It split the edge block that it made in the first one, a second layer of 24 one-predecessor phis on the exit of `regpressure`: 24 more moves in each outer round.
- **The weight of the interval in the test of weight.** It counts an argument of a phi at the depth of the phi, so the argument that the preheader gives the header of an inner loop counted as a use in that loop: `regpressure` split a value of three accesses for 1.5 M rounds, +0.18% instructions.
- **No undo.** In `quick_sort` of `sort` both the value and its load went to the frame in the second allocation: +0.18% instructions.
- **A threshold on the share of the spilled weight that the splits save, or on the ratio of the weights.** No static measure separated the programs that gain from the ones that lose: `bigint_mul` gains 12% at a share of 0.085, `rel_tree_walk` and `sort` lost at 0.72 and 0.85.

## Measures (2026-12-11)

Each against the compiler of master on the same tree (`0c585e1b`):

- **The cost of a build of `src/driver`** (instructions, `--threads 1`, the compiler with the split built by the compiler of master): release +0.56%, debug +0.03% (three runs of master spread over 0.075%), `check` 0. The decisions cost 0.09 points of it and the second and third allocations 0.48 points: 40 procedures split, 34 keep their splits and 6 undo them. Reusing the graph of the first allocation would save 0.06 points. The compiler built with the split runs its own builds in the same instructions: its loops do not have this shape.
- **Bytes**: each debug output of `src/driver` keeps its bytes; the release outputs change, the Windows executable −512 bytes, the ELF object −880 and the COFF object −784. 4 of the 66 builds of `benchmarks/` change: `bigint_mul`, `json_scan`, `knucleotide` and `sort`.
- **Instructions**: `bigint_mul` −12.14%, `json_scan` −0.05%, `knucleotide` and `sort` (undone) 0.00%.
- **`bench --cycles`** (7 runs, the least): `bigint_mul` −5.8%, from 1.14 to 1.08 times C. `chacha20`, `threaded_vm` and `regpressure`, the loops under pressure, keep their bytes: their evictions are of values used in the loop, the case that the scan by density decides. `json_scan` +5.5% in three rounds of 5 runs: its hot procedure `scan_json`, 87% of its cycles, keeps its bytes and moves 48 bytes earlier, as `build_document` before it is 46 bytes shorter; the loss is the alignment of its loop, not the split.
- **Tests**: `tests/register_split_loop.fm`, in both modes against `#run`: a value of an outer loop split around an inner loop, and the `quick_sort` whose split is undone. The verifier of `arm64_reach` checks each allocation of arm64 in release (902 builds), and 300 cases of `formulatool fuzz` give no finding.

## What remains

- **An update of the intervals in place of the second allocation**: the split changes the liveness of the value and of its load alone, so the positions of the two new instructions and the intervals of these two values are enough. It removes most of the cost, and the splits around an outermost loop can come back.
- **One rule of eviction** needs a split at another place: 95% of the evictions where the two rules differ are of values that the loop of the eviction reads.
