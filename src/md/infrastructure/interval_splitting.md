# Splitting the interval of an evicted value

Status: **designed on 2026-12-11, in the night mode of the owner; no step built.** The entry of `ROADMAP.md` names the problem: a value has one location for its whole life, so the allocator evicts a value used everywhere for a short value of a loop, and release scans twice to keep the better of two rules of eviction ([compiler_architecture.md](compiler_architecture.md), "In release, the scan runs a second time").

## The constraint that decides the design

The selection of amd64 reads one location for each value: `alloc.value_reg[v]` or `alloc.value_slot[v]`, about 100 times in `src/backend/amd64/select.fm`, and so do the verifier (`backend.allocation_verify`) and the printer of `formula ir`. The splitting of Wimmer and Franz (2010) gives each part of an interval its own location, so each of these readers asks for the location of a value at an instruction, and the selection writes the moves between the parts and on each edge where the locations differ. That changes each reader at once.

## Decision: split the value in the IR, not the interval

The split is a new value in the IR, so each value keeps one location and no reader changes:

1. **The first scan records each eviction**: the evicted value, its weight, and the hot loop of the position where the eviction happened (`Ra_Interval.used_in_loops`, `pass_through_loops`).
2. **A value used everywhere and evicted in a loop that does not read it is split around the loop**: a `Store` of the value to a slot of its own before the preheader, and a `Load` of a new value after each exit, whose uses after the loop take the new value; a loop with several exits takes a phi, as `split_call_free_loop_exits` does for the exits of a call-free loop. Inside the loop the value is in memory; outside it, in its register.
3. **The scan runs once more on the split IR**, in place of the scan by whole weight. Release keeps one rule of eviction, by density; debug keeps one scan and no split.

Refused: the parts of an interval in the allocator (Wimmer and Franz), which changes each reader of a location for the gain that the split in the IR gives on the shapes that fail today; a split before the first scan, from an estimate of the pressure of each loop, which splits values that the scan would have kept in registers.

## The shapes that decide each step

- `check_stmt`: `p := bc.program` (weight 90,727) went to the frame for a value of weight 2,304: +1.9 M instructions on `check src/driver` with the scan by density alone.
- `chacha20`, `threaded_vm`, `regpressure`: the temporaries of a loop under pressure go to the frame one after the other with the scan by whole weight alone (+45%, +45%, +30% of instructions).
- `words`: −5.15% with the two scans.

## Steps

1. **Measure**: the count of evictions of a value of a heavier weight than the new one, with the loop of each, over `src/driver` and `benchmarks/`; the procedures where the second scan wins today (408 of 922).
2. **The split around a loop**, after the first scan, then the second scan on the split IR; the scan by whole weight stays until step 3 shows that the split wins each shape above.
3. **One rule of eviction**: remove the scan by whole weight when the split gives the same instructions or fewer on `check src/driver`, `words`, `chacha20`, `threaded_vm` and `regpressure`, and a release build of `src/driver` costs no more.

Each step lands with its test (a procedure of the shape of `check_stmt` and one of `chacha20`, with their instructions), the bytes of each output, and the cost of a build of `src/driver`.
