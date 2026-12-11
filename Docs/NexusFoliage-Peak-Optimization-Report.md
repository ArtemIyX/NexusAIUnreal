# AI-12 NexusFoliage peak optimization

All three target workloads stayed below the 1.300 ms grid traversal limit in all seven final portable Release runs. The unique-origin mix was the highest at 1.003 ms. In UE 5.7 Development Editor with coarse CPU tracing, the dense and unique-origin grids peaked at 0.868 ms and 0.867 ms respectively.

## Portable Release benchmark

Baseline `a5fa770`, five runs. Optimized runtime `fda62e9`, seven runs. Each run samples 300 frames per scenario with default scheduling. Mean and P99 are medians of the per-run values. Worst is the highest frame across all runs. All times are in microseconds.

| Workload | Grid mean before → after | Grid P99 before → after | Worst grid before → after | Whole update P99 before → after |
|---|---:|---:|---:|---:|
| Empty | 6.86 → 7.03 | 46.6 → 46.9 | 99.3 → 91.8 | 85.9 → 89.6 |
| Sparse | 10.96 → 6.65 | 139.4 → 82.9 | 160.5 → 149.2 | 177.3 → 119.8 |
| Dense | 93.47 → 27.14 | 1409.3 → 406.9 | **1765.2 → 489.3** | 1459.1 → 444.4 |
| Tile seams | 40.17 → 14.29 | 599.1 → 218.3 | 876.3 → 331.0 | 633.9 → 254.4 |
| Streamed fallback | 34.08 → 11.83 | 510.5 → 178.2 | 602.4 → 331.1 | 547.2 → 213.0 |
| Saturated | 9.23 → 5.19 | 137.4 → 76.0 | 144.7 → 173.9 | 206.4 → 155.2 |
| 100 near / 500 far | 143.75 → 51.21 | 1167.4 → 417.6 | **1474.5 → 455.9** | 1663.2 → 954.3 |
| 100 near / 500 far, delayed | 143.98 → 52.10 | 1104.5 → 392.5 | 1251.2 → 572.9 | 1558.6 → 912.0 |
| Near only | 141.84 → 49.53 | 1162.3 → 413.3 | 1239.6 → 601.0 | 1334.7 → 610.5 |
| Far only | 1.69 → 1.63 | 42.3 → 41.1 | 60.8 → 65.9 | 439.1 → 449.5 |
| 100 near / 500 far, unique origins | 334.35 → 119.01 | 2671.4 → 900.2 | **2850.6 → 1003.2** | 3173.3 → 1449.8 |

Work and result counters matched across all scenarios. The unique-origin mix still schedules 64,000 samples and records 7,980 media budget failures. Its exact sample reuse count remains zero. The regular mix retains 36,880 exact reuses. All runs registered zero tracked allocations after preparation. Prepared snapshot sizes changed from 48,776 to 50,184 bytes for dense and from 21,608 to 22,624 bytes for both mixes.

## Unreal Insights

Times below are inclusive and measured on each capture's worst grid frame. The solver and normalization timers are nested inside analytic intersections. Far averaging recorded events across the mixed run, on frames other than its worst grid frame. Detailed instrumentation adds CPU trace overhead and has different event counts before and after the change. Coarse captures retain grid and tier scopes.

| Scope | Unique mixed before, detailed (µs) | Unique mixed after, detailed (µs) | Dense after, detailed (µs) |
|---|---:|---:|---:|
| Grid traversal | 6262.7 | 2676.9 | 1589.0 |
| Near tier | 6213.8 | 2629.5 | 1501.8 |
| Far tier | 0 | 0 | 74.8 |
| Tile lookup | 133.9 | 132.4 | 34.2 |
| Cell lookup | 291.3 | 231.4 | 110.3 |
| Near analytic intersections | 4544.0 | 992.3 | 1071.7 |
| Normalize ellipsoid | 696.5 | 59.3 | 14.7 |
| Scalar solver / four-lane solver | 3559.0 | 287.5 | 444.5 |
| Far cell averaging | 0 | 0 | 11.6 |
| Regional fallback | 156.5 | 150.8 | 0 |

Near ellipsoid chords dominated the mixed peak. Across 180 frames, the original trace recorded 528,000 normalization scopes. The updated trace recorded 28,800 normalization scopes and 141,600 four-lane solve scopes with identical counts of logical cells and analytic tests. Reusing the normalized direction cuts per-shape arithmetic, and batching compatible shapes preserves each lane's arithmetic and the order in which the marcher consumes hits and debits its budgets. A miss can compute up to three extra physical lanes. Inlining and the bounded direct tile lookup reduce overhead around the solve. The direct table applies only when its bounds and memory fit the snapshot budget, with sorted lookup available otherwise.

## Verification

| Check | Command or entry point | Result |
|---|---|---|
| Portable Debug and Release | `cmake -S Tests/Standalone/<suite> -B <build> -G "Visual Studio 18 2026" -A x64`, `cmake --build <build> --config <config>`, `ctest --test-dir <build> -C <config> --output-on-failure --no-tests=error` | Foliage 4/4 and Vision 5/5 in each configuration |
| Unreal Development Editor | UE 5.7 `Build.bat NexusAIExampleEditor Win64 Development` | Built with detailed and coarse scope settings |
| Scoped Unreal automation | `Automation RunTests NexusAI.Foliage+NexusAI.Vision` with `-notrace` | 6 passed, zero warnings and failures |
| Unreal trace workloads | `Automation RunTests NexusAI.Foliage.Insights.Workload` with `-trace=cpu,frame,bookmark,counters`, `-NexusFoliageUniqueOrigins`, and `-NexusFoliageDense` for the dense runs | Detailed and coarse captures exported with `TimingInsights.ExportTimingEvents` |
| Replay parity | `FoliageBenchmark --replay-unique <file>`, `FoliageBenchmark <file>`, and `VisionParity <file>`, then `fc.exe /b` against each reference | Unique-origin fixture, composed replay, and AI-11 solid-only replay all byte-identical |

The paired scalar and packet regression test compares visibility bits with equivalent shapes that force scalar solves. The tile lookup test constrains the snapshot budget to verify identical near and far results via sorted lookup.

## Evidence and commits

Local evidence root on the benchmark machine is `%TEMP%/NexusFoliage-AI12-peak-pass`. Baseline portable CSVs are in `%TEMP%/NexusFoliage-AI12-rerun-20261211/after-*.csv`. Optimized CSVs and replay files are in `verified/`, and `summary.csv` contains the aggregate. Unreal automation results are in `final-report/index.json`. The `before/`, `packet-unique/`, `packet-dense/`, `packet-coarse/`, and `packet-dense-coarse/` folders each hold `unique.utrace` and `unique-events.csv`. The directory identifies the workload.

| Commit | Scope |
|---|---|
| `c59c0f7` | Unique-origin replay fixture and guarded solve instrumentation |
| `c4db96a` | Reused chord coefficients and guarded native scalar arithmetic |
| `f6ac7ff` | Inlined hot scalar operations on MSVC |
| `265ead0` | Optional bounded direct tile lookup and fallback parity test |
| `d26c5b4` | Dense Unreal Insights fixture |
| `fda62e9` | Four-lane chord solves and scalar parity coverage |

These are synthetic sampled results on Windows x64. The accelerated path requires MSVC x64 and CPU and OS support for AVX/FMA. Other builds and incompatible groups use scalar solves, with no measured peak budget here. Whole-update timing includes scheduling, providers and receipt handling. The 1.300 ms target applies to the grid scope. Live-world driver performance was outside these measurements.
