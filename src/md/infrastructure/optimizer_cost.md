# Optimizer cost model

## Decision

Start with an opt-in `formula ir <file> <procedure> --release --cost` report on actual compiler IR.
Keep cost walks and allocations out of normal builds. Report the stage, scope, units, limits and reason for each decision.
A score never establishes legality. An SSA dependence chain is not a machine schedule.
Never label an uncalibrated estimate as measured cycles.

Two experiments explain this order. A byte branch removed 3.40% of BFS instructions.
Reusing a dead rotation input removed 4.06% of ChaCha20 instructions.
Median cycles rose by 0.83% and 0.53% across 13 stack positions. Neither change survived.
Sharing a JSON delimiter mask caused a spill. See the [measurements](speed_budget.md#rejected-instruction-selection-at-7e79a805).

## First observation

Read the final release SSA before register allocation. Use the same lowering and optimization as the dump.
Count explicit operations and follow the longest local operand path. Parameters, phis and external values are inputs.
Trace a natural back edge from its phi argument to the same header phi. Stop at other header phis.
This tests structural dependence only. It cannot prove that a path executes or that two addresses are independent.

Propagate each use backwards to its definition. A phi uses each argument on its own incoming edge.
Use the allocator's home predicate and register classes. Count the union at exits and scan instruction boundaries backwards.
Compare two adjacent, independent, nontrapping integer operations in either order. The outer live sets are identical.
Only the middle set changes. Prefer a swap only if it lowers the integer peak of the entire block.
Count the exit once and each boundary before a non-Nop instruction once. Track the maximum, its multiplicity
and the next smaller count in one backward scan. Only the pair at a unique maximum can improve the peak.
Keep that candidate separately from the smallest swapped middle count. The latter gives a representative
comparison when no exchange wins. Report both block peaks and keep the original order on a tie.
This avoids a target timing assumption. Never apply the exchange. Decline a comparison without a legal pair.
Bound the input tables and charge graph visits to a shared budget. Discard incomplete results.
Assembly and expansion declarations lack standalone SSA. Report that boundary and continue with the other procedures.
An actual lowering failure still fails the command. Do not mask it as a missing cost estimate.

## Five connected analyses

1. **Transformation cost.** Compare the existing form and a legal alternative on the same region.
   Keep work, dependence depth, memory traffic, branch risk and code size separate.
   Keep the current form if a decision depends on an unsupported operation or unknown target cost.
   Do not add independent latency and throughput estimates as if they ran in sequence.
2. **Register pressure.** Track simultaneous live values by register class. Account for live-ins, live-outs and phi edge uses.
   Compare estimates with actual reloads and spills. Live counts are not spill counts.
   Consider shortening a live range, splitting it or recomputing a cheap value before evicting another.
3. **Loops.** Separate loop-carried dependencies from independent operations in one iteration.
   Compare scalar, unrolled and vector forms with their guards, tails, code size and pressure.
   Preserve trap order and writes before a failing iteration. Never infer a trip count from one trace.
4. **Checker evidence.** Reuse bounds, disjoint storage, lifetime and call-site facts only while their operands and scope remain valid.
   Distinguish a missing proof from a proven violation. Effects alone do not prove purity or disjoint storage.
   A profile can rank a legal specialization. It cannot replace a required guard.
5. **Machine dependencies.** After selection, account for true dependencies, flags, address generation, implicit operands and register constraints.
   Distinguish instruction latency, reciprocal throughput, micro-operations, execution ports, fusion and encoded bytes.
   Calibrate scheduling separately from the ISA allowed by `--cpu`. Tuning must never authorize a new instruction.

## Branches and profiles

Keep edge frequency separate from predictability. Alternating and random outcomes can have the same frequency.
Consider fall-through layout, moving cold paths and conditional moves. Include the work of computing both arms.
Never speculate a trap, a volatile access or an effect. Evaluate cache locality and indirect targets on real inputs.
A future optional profile needs stable identities and a source fingerprint. Reject stale records.
Keep profiling and expensive schedule exploration out of the default release budget.

## First experiment and acceptance

Use bounded, iterative analysis. Identify local estimates explicitly. On a cycle, unsupported input or exhausted budget,
report missing evidence rather than a zero cost or an invented dependency. Do not retain IR references after arena reset.
Contrast a serial chain with independent work. Check a loop with a recurrence, a call or memory barrier and register pressure.
Inspect real procedures from BFS, JSON scanning and ChaCha20 without changing the benchmarks.

Keep ordinary IR dumps and generated program bytes unchanged. Compare identical inputs with the reference compiler.
Use the [release gate](speed_budget.md#release-self-build-gate): at least 1,000,000 physical lines/s at the median,
16 threads on workhorse, compiler cache disabled. Report the last 24 and the number of passing builds.
At `91c30ffc`, 248,198 lines took 237.75 ms at the median (63/80 at the floor; last 24: 246.65 ms).
Check identical inputs separately so adding compiler source cannot buy a speedup.
Before changing code generation, compare results with C and use paired user cycles at multiple stack positions.
Keep instruction counts as diagnostic evidence. Reject a transformation that wins only on its own estimate.

## Whole-block comparison at 1168ebf5

The first rule compared the three boundaries around a pair. It recommended 82 swaps in the compiler.
A peak elsewhere in the block can make the local improvement irrelevant.
The whole-block rule recommended six swaps. In each case, the estimated integer peak fell by one.

| Procedure | Block | Current | Swapped |
|---|---:|---:|---:|
| `eval_const_u128` | b37 | 6 | 5 |
| `sys_list_fm_files` | b18 | 14 | 13 |
| `ir_cfg_compute` | b8 | 14 | 13 |
| `interpret_go_vectors` | b17 | 15 | 14 |
| `linux_start` | b4 | 8 | 7 |
| `dynamic_executable_file` | b86 | 51 | 50 |

Run `formula ir src/driver -O --cost` to reproduce the report.
Of 9,002 SSA inputs, 42 exceeded the analysis limits. One additional assembly declaration had no standalone SSA.
The debug and release compilers printed identical reports. All 43 test steps passed.
BFS, JSON scanning and ChaCha20 had no winning pair in the inspected procedures.
Their ordinary release dumps and executables matched `91c30ffc` byte for byte.
The six estimates do not establish fewer spills or faster execution.

### Release throughput on workhorse

Compare the Linux amd64 release fixed points at `91c30ffc` and `1168ebf5`.
Use 16 threads and `--cache never`. Alternate the order and discard 60 warm-up pairs per row.
Compare every output with its single-thread reference. The candidate builds 248,654 lines and the reference builds 248,198.

| Input | Reference median (ms) | Candidate median (ms) | Candidate wins | Candidate at floor | Candidate last 24 (ms) |
|---|---:|---:|---:|---:|---:|
| Self-build, first series | 251.35 | 251.00 | 37/80 | 21/80 | 251.05 |
| Reference sources and library | 262.50 | 260.70 | 40/80 | 16/80 | 250.60 |
| Self-build during another compiler suite | 541.20 | 541.65 | 40/80 | 1/80 | 556.95 |
| Self-build, reserved interval | 249.50 | 249.30 | 36/80 | 30/80 | 249.10 |

In the reserved interval, the candidate reached **997,409 lines/s**. It missed the median limit by 0.646 ms.
The reference also missed its limit, with 33 of 80 builds at the floor.
The paired median favored the reference by 0.65 ms. The two independent medians do not establish a speedup.
On identical inputs, both compilers reproduced the reference binary.
Two single-thread runs each on CPU 4 used 10,450,877,449–10,450,882,327 user instructions for the reference
and 10,450,864,145–10,450,869,907 for the candidate. Keep the report opt-in. The throughput gate remains open.

## Full unrolling of short SIMD loops

The baseline AoSoA tile loop runs two four-lane iterations. Clang emits one straight-line body per tile.
Use the existing full-unroll budget for straight-line SIMD bodies with constant bounds and a positive constant step.
For a step greater than one, require 64-bit induction arithmetic and an exact final step to the limit.
Compute the distance in unsigned arithmetic after checking the endpoint order in the comparison's signedness.
Each iteration then stays in range, even when a signed induction crosses zero. Leave narrower inductions as loops.
Keep the existing step-one rule for scalar unrolling and rotation. Bound whole-procedure checks of compare uses.

Clone each iteration in order. This removes loop control without moving loads, stores or traps across iterations.
The optimization does not need disjoint addresses or different floating-point rules.
After constant folding, fold the constant index of a cloned vector access into its displacement when it fits.
Leave scalar and pre-existing vector addresses to the existing address fold. A global constant-index fold also changes
unrelated scalar code, such as the array loads in BFS.

Keep a vector broadcast in a nested loop's entry block when the enclosing loop contains a non-pure call.
Hoisting it across the enclosing back edge can extend its lifetime across a call on an unrelated path.
In the AoSoA integrator, that change trades one broadcast per tick for reloads in every tile.
The entry block keeps the broadcast outside the nested loop, where repeated use matters most.
