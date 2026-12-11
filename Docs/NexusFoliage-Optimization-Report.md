# NexusFoliage peak optimization results

AI-12 · December 11, 2026 · Scalar reference fixture commit `a6cc301` · Verified code tip `44f900a`

The portable 100-near/500-far grid median peak dropped from **5.197 ms to 1.211 ms**, and the worst observed peak dropped from **5.244 ms to 1.381 ms**. The final median meets the reference peak target. The worst run and dense benchmark still exceed it. The default composed and solid-only replay outputs match their baselines byte for byte. [Optimization plan](NexusFoliage-Optimization-Plan.md)

## Local checkpoints

| Commit | Scope |
| --- | --- |
| `07767fe` | Measure-driven optimization plan |
| `fc3063b` | Preserve tier events and separate coarse tracing from expensive cell-level scopes |
| `a6cc301` | Composed replay, near-only and far-only workloads |
| `c93475a` | Store analytic chords per ray and preserve clipping and logical work |
| `10eb2a0` | Carry tile lookup and loaded state across cell steps |
| `d30c1bd` | Derive sorted tile-local occupied cell ranges at snapshot build |
| `2179ccf` | Reuse exact completed queries within a submitted batch, check remaining work before replaying a result |
| `44f900a` | Opt-in initial phase spreading for ordinary Vision pairs |

Reviewed scoped diffs and checked whitespace. Default cadence, near analytic semantics, far averaging, tile fallback, and logical work charging are retained. The ray-local cache uses a fixed 64-entry stack table with a validity bitmap. The batch cache uses prepared state and stores indexes into the current batch and result buffer. It matches segment bits, sample time, snapshot revision, tier, and purpose. A cache miss or insufficient budget follows the reference path. Both caches preserve current ray order.

## Portable Release

MSVC 19.51 x64, strict floating point, Ryzen 9 9950X3D. Three 300-frame runs per variant. Grid provider times are in µs. Mean and P99 are medians across the three runs. Worst is the largest observed peak. Idle frames contribute zero. [All stages](<C:/Users/xeuse/AppData/Local/Temp/NexusFoliage-AI12-optimization/benchmark-summary.csv>) · [Scalar run](<C:/Users/xeuse/AppData/Local/Temp/NexusFoliage-AI12-optimization/scalar/benchmark-1.csv>) · [Optimized run](<C:/Users/xeuse/AppData/Local/Temp/NexusFoliage-AI12-optimization/final/benchmark-1.csv>)

| Workload | Scalar mean / worst | Optimized mean / worst | Optimized P99 |
| --- | ---: | ---: | ---: |
| Empty | 13.36 / 169.10 | 6.88 / 59.70 | 45.40 |
| Sparse | 31.51 / 397.70 | 11.02 / 156.20 | 139.80 |
| Dense | 295.80 / 4771.50 | 92.92 / 1454.20 | 1395.20 |
| Tile seams | 117.88 / 1837.80 | 39.47 / 621.20 | 592.70 |
| Streamed fallback | 64.18 / 1313.30 | 33.96 / 601.70 | 513.80 |
| Saturated | 16.02 / 316.30 | 9.31 / 147.50 | 140.70 |
| 100 near / 500 far | 630.37 / 5243.60 | 144.38 / 1381.30 | 1168.70 |
| Delayed mixed | 953.86 / 5226.10 | 143.88 / 1220.30 | 1101.30 |
| Near only | 608.55 / 5150.60 | 140.82 / 1194.30 | 1153.10 |
| Far only | 16.06 / 521.70 | 1.67 / 67.80 | 41.90 |

| Mixed checkpoint | Mean µs | Median peak µs | Worst µs |
| --- | ---: | ---: | ---: |
| Scalar | 630.37 | 5196.50 | 5243.60 |
| Chord cache | 340.30 | 2769.00 | 3065.90 |
| Tile cursor | 328.60 | 2663.80 | 2670.30 |
| Tile-local cell index | 327.67 | 2689.70 | 2710.20 |
| Exact batch reuse, final default | 144.38 | 1210.50 | 1381.30 |

The tile-local index's benefit is clearer on far-only rays. Before batch reuse, the median far-only peak decreased from 387.5 µs after the cursor to 365.9 µs after the index. The immediate mixed workload reused 36,880 of 64,000 provider queries and retained the original 7,980 budget failures. The delayed workload retained its original 24,600 stale results, 15 backpressure frames, and 1,500 missed engaged deadlines. The tests and all timed workloads recorded zero post-prepare allocations. The mixed snapshot rose from 21,424 to 21,608 bytes across ten tiles. Provider reserved bytes rose from 396,464 to 400,576, including the batch table and its diagnostic counter. Join reserved storage stayed at 696,440 bytes.

### Unique origins and opt-in scheduling

The no-reuse comparison isolates phase spreading. A 200 ms initial spread applies to ordinary pairs only, stays within a refresh interval, and leaves engaged acquisition immediate. This changes first-sample timing and is disabled by default. Configuration is `FVisionProfile::MaxInitialRefreshDelayUs` in microseconds.

| 100 near / 500 far with distinct origins | Grid mean µs | Grid P99 µs | Worst peak µs | Scheduled | Deferred | Media failures | Maximum due age µs |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| Synchronous, reuse disabled, default cadence | 332.02 | 2657.40 | 2950.20 | 64,000 | 30,700 | 7,980 | 33,412 |
| Synchronous, reuse disabled, 200 ms spread | 394.63 | 598.00 | 766.70 | 64,000 | 0 | 0 | 16,666 |

With reuse enabled and default cadence, the unique-origin fixture recorded zero reuse hits and a 2.712 ms worst peak. Phase spreading completed more logical work inside its budget, which explains the higher mean despite the smaller peak. The test verifies that initial ordinary samples fit the configured window and engaged work starts immediately. The experiment does not establish production first-sighting or downstream stage-distribution tolerances. [Unique control](<C:/Users/xeuse/AppData/Local/Temp/NexusFoliage-AI12-optimization/no-batch-reuse-1.csv>) · [Spread run](<C:/Users/xeuse/AppData/Local/Temp/NexusFoliage-AI12-optimization/spread-unique-1.csv>)

## Unreal Development Editor

UE 5.7.4 Win64. Six scoped `NexusAI.Foliage+NexusAI.Vision` tests passed in each of three trace-off runs and in the coarse and detailed trace runs. All 180-frame mixed captures scheduled 38,800 rays, visited 484,400 logical cells, charged 988,800 logical intersections, and reported zero stale and failed results with two retained revisions.

| Metric | Baseline | Optimized |
| --- | ---: | ---: |
| Trace-off whole-update peak | 3.164 ms in the prior tier run | 0.764 ms worst of three runs |
| Coarse grid mean across all frames | 0.283 ms | 0.00561 ms |
| Coarse grid P99 | 2.705 ms | 0.0426 ms |
| Coarse grid peak | 2.745 ms | 0.0474 ms |
| Detailed grid peak | 4.964 ms in the prior tier run | 0.0946 ms |
| Logical analytic tests / physical solves | 988,800 / 988,800 | 988,800 / 10,560 |

The optimized detailed trace records 616 physically marched queries and 38,184 batch reuse hits inferred from the 38,800 admissions. The Editor fixture intentionally shares origins and endpoints, so its reuse rate is fixture-specific. Use the unique-origin numbers for the no-reuse case. Fine scopes identify physical solves and report nested operations separately. Trace-off C++ allocation probes supply allocation evidence. Some UE Insights logs reported memory-tag analyzer messages during CPU capture export. CPU timing exports and automation completed successfully. [Coarse trace](<C:/Users/xeuse/AppData/Local/Temp/NexusFoliage-AI12-optimization/editor/foliage-coarse-final.utrace>) · [Detailed trace](<C:/Users/xeuse/AppData/Local/Temp/NexusFoliage-AI12-optimization/editor/foliage-detailed-final.utrace>) · [Trace-off log](<C:/Users/xeuse/AppData/Local/Temp/NexusFoliage-AI12-optimization/editor/automation-untraced-2.log>)

## Replay and verification

- Portable Debug and Release builds passed Foliage 3/3 and Vision 5/5 in both configurations. The scoped tests cover the analytic oracle, nonbinary and negative seams, budget failure, fallback, cancellation, ownership, replay determinism, and allocations. The reuse regression checks that two identical results use separate logical budget and the third still fails under exhaustion.
- `fc.exe /b` matched all **21,685,536 bytes** of composed media results and ordered Vision observations and transitions after each exact optimization. SHA-256 `f8fce9f0121f1ef7667449795b6dcb7add5051bdd5ced2f6e47e41396490be54`. Timings, padding, and footprint counters are outside the replay. [Scalar replay](<C:/Users/xeuse/AppData/Local/Temp/NexusFoliage-AI12-optimization/scalar/replay.bin>) · [Final replay](<C:/Users/xeuse/AppData/Local/Temp/NexusFoliage-AI12-optimization/final/replay.bin>)
- The default **13,940,160-byte** solid-only Vision stream matched AI-11 again. Phase spreading is opt-in. The solid serializer compares established behavioral fields and reports storage separately. [Solid-only replay](<C:/Users/xeuse/AppData/Local/Temp/NexusFoliage-AI12-optimization/solid-replay.bin>)
- Verification used CMake VS 18 2026 x64 and CTest with `--output-on-failure --no-tests=error`, followed by Unreal Development Editor and automation with `-NullRHI`. Set `NEXUSFOLIAGE_INSIGHTS=1` for coarse scopes and additionally `NEXUSFOLIAGE_DETAILED_INSIGHTS=1` for per-cell scopes. Use `FoliageBenchmark <replay.bin>` for binary output, `--no-batch-reuse` for the diagnostic baseline, and `--spread-unique` for the opt-in schedule experiment. [Portable runner](<C:/Users/xeuse/AppData/Local/Temp/NexusFoliage-AI12-optimization/workloads.ps1>) · [Policy runner](<C:/Users/xeuse/AppData/Local/Temp/NexusFoliage-AI12-optimization/compare-policies.ps1>) · [Editor runner](<C:/Users/xeuse/AppData/Local/Temp/NexusFoliage-AI12-optimization/verify-editor.ps1>) · [Summary script](<C:/Users/xeuse/AppData/Local/Temp/NexusFoliage-AI12-optimization/summarize.py>)

## Remaining limits

The default portable dense and unique-origin workloads exceed the reference peak target, and one original mixed run reached 1.381 ms. The unique-origin policy experiment meets the timing target with changed acquisition timing. Keep that policy opt-in pending application latency requirements. Further DDA approximations, asynchronous execution, and candidate selection changes remain separate experiments. Benchmark evidence uses synthetic foliage and scripted solid rays. Production bush accuracy and live Chaos or Box3D backend costs remain unmeasured.
