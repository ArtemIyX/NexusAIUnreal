# NexusBeliefs optimization results

All ten optimizations from the [hotspot analysis](NexusBeliefs-Hotspots.md) were implemented on AI-13. In the shared-origin live Unreal workload, mean frame time fell 7.4% with capture off and 7.4% with capture on. Mean portable time fell in all six paired workloads. The table reports the combined change set. Per-scope changes indicate where time moved, with no individual-change ablation.

## Live Unreal before and after

UE 5.7.4 Development Editor, Win64 NullRHI, Ryzen 9 9950X3D. Each build ran three pairs of 120 frames with 100 near and 500 far listeners using scripted evidence and real collision, Recast, and Foliage. Both builds used the instrumentation opt-in. The off runs used `-notrace`. The on runs used `-trace=cpu,frame,bookmark,counters`. Each result is the median of the three run-level statistics in microseconds.

| Trace setting | Mean before → after | Mean change | P95 before → after | P99 before → after | Max before → after |
| --- | ---: | ---: | ---: | ---: | ---: |
| Off | 802.9 → 743.8 | −7.4% | 1,026.4 → 1,018.0 | 1,312.6 → 1,181.2 | 1,418.9 → 1,489.7 |
| On | 795.2 → 736.4 | −7.4% | 994.9 → 996.8 | 1,145.3 → 1,101.2 | 1,400.8 → 1,369.6 |

The work counts stayed at 17,400 association visits, 85,604 nav queries, 144,000 logical coverage checks, and 9,000 qualified coverage samples. The new phase cache reused 8,910 of 9,000 solves with the shared origin. Both builds recorded zero RuntimeSupport allocation attempts during the timed frames. Prepared listener storage rose from 22,824,000 to 22,920,000 bytes (+0.42%). The copied Recast graph has a separate byte cap.

| Guarded operation | Exclusive mean before → after (µs/frame) | Mean change | P99 before → after |
| --- | ---: | ---: | ---: |
| Mode reduction | 65.3 → 51.2 | −21.5% | 85.3 → 85.4 |
| Particle prediction | 56.0 → 46.4 | −17.2% | 133.8 → 94.8 |
| Candidate state staging and copy | 54.2 → 52.5 | −3.0% | 136.2 → 103.7 |
| Negative coverage | 39.7 → 37.3 | −6.2% | 49.2 → 45.1 |
| Physical coverage capture | 34.3 → 5.0 | −85.4% | 70.2 → 13.1 |
| Reappearance | 34.1 → 31.8 | −6.7% | 40.7 → 37.3 |

Exclusive timings assign nested events to the deepest recorded scope inside each workload frame. The core Update wrapper residual was 197.3 → 198.3 µs/frame. In a separate trace-off control with 100 unique origins, the optimized executable recorded zero hits with cache lookup enabled and disabled. Physical probe time was 36.7 µs/frame with lookup disabled and 38.9 µs/frame with lookup enabled. This one pair exposed lookup overhead in the no-hit case. The large shared-origin probe gain depends on duplication.

[Baseline exclusive timings](C:/Users/xeuse/AppData/Local/Temp/NexusBeliefs-AI13-replay/verification/hotspots-exclusive.csv) · [Optimized exclusive timings](C:/Users/xeuse/AppData/Local/Temp/NexusBeliefs-AI13-replay/verification/optimized/hotspots-exclusive.csv) · [Optimized trace 1](C:/Users/xeuse/AppData/Local/Temp/NexusBeliefs-AI13-replay/verification/optimized/pair-1/beliefs.utrace) · [Optimized trace 2](C:/Users/xeuse/AppData/Local/Temp/NexusBeliefs-AI13-replay/verification/optimized/pair-2/beliefs.utrace) · [Optimized trace 3](C:/Users/xeuse/AppData/Local/Temp/NexusBeliefs-AI13-replay/verification/optimized/pair-3/beliefs.utrace)

[Unique origins, lookup disabled](C:/Users/xeuse/AppData/Local/Temp/NexusBeliefs-AI13-replay/verification/optimized/unique-uncached/Automation.log) · [Unique origins, lookup enabled](C:/Users/xeuse/AppData/Local/Temp/NexusBeliefs-AI13-replay/verification/optimized/unique-cached/Automation.log)

## Portable before and after

Fresh MSVC x64 Release builds of `adafb80` and the optimized sources ran three pairs in alternating order. Values are median run statistics in microseconds per workload frame. All six workloads recorded zero conventional C++ allocations and zero RuntimeSupport allocation attempts after preparation.

| Workload | Mean before → after | Mean change | P95 before → after | P99 before → after | Max before → after |
| --- | ---: | ---: | ---: | ---: | ---: |
| Steady | 40.27 → 35.88 | −10.9% | 44.80 → 37.90 | 58.40 → 42.80 | 67.80 → 54.90 |
| Delayed and reordered | 57.47 → 54.51 | −5.2% | 64.00 → 57.50 | 72.70 → 60.40 | 75.70 → 62.20 |
| Anonymous dense | 705.06 → 642.01 | −8.9% | 811.40 → 748.60 | 849.40 → 779.90 | 878.60 → 781.50 |
| Pool saturation | 205.17 → 198.47 | −3.3% | 218.80 → 212.90 | 231.90 → 231.80 | 241.70 → 243.10 |
| Missing tiles | 34.73 → 29.12 | −16.2% | 43.40 → 38.60 | 49.50 → 42.10 | 61.90 → 50.10 |
| 100 near / 500 far | 286.39 → 280.43 | −2.1% | 391.80 → 388.50 | 438.60 → 429.10 | 562.20 → 580.80 |

Mixed portable prepared storage fell from 29,609,600 to 29,347,200 bytes. The original dense fixture uses overlapping gates, so its association candidate count stayed unchanged. A spaced batch regression independently verifies spatial pruning against the linear path.

[Portable comparison CSV](C:/Users/xeuse/AppData/Local/Temp/NexusBeliefs-AI13-replay/verification/optimized/portable-pairs/comparison.csv) · [Paired-build runner](C:/Users/xeuse/AppData/Local/Temp/NexusBeliefs-AI13-replay/rerun-portable-comparison.ps1)

## Implementation and verification

1. **Mode reuse** copies published particle modes across updates while particles are unchanged. Motion, reseeding, and reweighting invalidate them. Gaussian fallback reads the already predicted track position.
2. **Node and region grouping** uses bounded keyed scratch, preserves each group’s summation order, and selects at most four modes with the existing region quota and tie order.
3. **Recast adjacency** offers a sorted borrowed span within a pinned revision. The cache uses spare byte budget and falls back to generic queries when it cannot be prepared.
4. **Due particle work** gathers due tracks from occupied blocks and keeps original slot order for query-budget admission and random draws.
5. **Sparse candidate copying** copies occupied particle blocks and their ownership while retaining the two-state publication boundary.
6. **Evidence retention** stores only fields needed for identity and integrity. Prepared key and raw-Vision indexes activate for larger searches. The oldest sample clock skips expiry passes when every row is still admissible.
7. **Coverage membership** indexes each particle block’s possible node, region, and node–region keys under the pinned revision. Exact geometry checks run for possible matches and wildcard samples. Logical coverage charges and key order are preserved.
8. **Reappearance prefilter** requires a current stream and epoch with both occluded and observed coverage before scanning tracks. The bounded physical step and contradiction checks still apply.
9. **Physical probe reuse** shares geometry results inside one synchronous phase with stable collision and pinned foliage. The caller supplies the same world, sample time, and nav and Foliage revisions. Each listener retains its own event identity and absence authorization.
10. **Association broadphase** uses bounded spatial bins for separated position batches. Particle support, wide Hearing observations, and overlapping gates keep the linear path. The exact scoring gate and stable track order remain in use.

Portable Beliefs CTest passed 6/6 in MSVC Debug, MSVC Release, and clang-cl Release. Targeted regressions exercised cached modes, tighter Recast allocation limits and fallback, spatial association against linear scoring, indexed raw-key rollback, and listener-specific authorization on a reused physical solve. The 22,840-byte canonical replay matched the baseline SHA-256 `dc75a32ecd04fdb1dec4a402614be05bff4f7ac0bae1aaf0fb1c0a073a4ada2d` in all three configurations.

UE 5.7.4 Development Editor and Win64 Shipping built. The full scoped Editor run passed 15/15 across Beliefs, Vision, Hearing, Attention, and Foliage, with the three existing transient-world crowd-manager startup warnings. The Shipping scope definition stayed off with the environment opt-in set. Development Editor was restored to its default trace-off configuration after collection. [Editor build and automation](C:/Users/xeuse/AppData/Local/Temp/NexusBeliefs-AI13-replay/verification/opt-checked-editor) · [Shipping build](C:/Users/xeuse/AppData/Local/Temp/NexusBeliefs-AI13-replay/verification/opt-checked-shipping)

[Portable verification logs](C:/Users/xeuse/AppData/Local/Temp/NexusBeliefs-AI13-replay/verification/opt-checked-portable) · [Canonical replay](C:/Users/xeuse/AppData/Local/Temp/NexusBeliefs-AI13-replay/verification/optimized/replay/replay-msvc-Release.bin)
