# NexusBeliefs hotspot analysis

UE 5.7.4 Development Editor, Win64 NullRHI, Ryzen 9 9950X3D, Windows 11 build 26300. Source baseline `AI-13` at `adafb80` plus profiling scopes. Three paired runs of `NexusAI.Beliefs.Insights.Workload` used the same executable built with `NEXUSBELIEFS_INSIGHTS=1`. Every pair ran once with `-notrace` and once with `-trace=cpu,frame,bookmark,counters`. Each run covered 120 frames with 100 near and 500 far listeners. The fixture uses scripted sightings with real Recast, collision, and Foliage queries on a transient world.

All six native runs passed and reported identical logical work. Each logged 17,400 association visits, 85,604 nav queries, 144,000 coverage checks, 9,000 qualified physical probes, 22,824,000 prepared bytes, and zero RuntimeSupport allocation attempts. Portable Debug and Release CTest passed after the scope changes. The canonical replay still matches the published `NBELG003` digest. The Editor was rebuilt with the trace opt-in disabled after collection.

## Guarded capture results

| Native mixed workload | Mean µs | P95 µs | P99 µs | Max µs |
| --- | ---: | ---: | ---: | ---: |
| Trace off | 802.9 | 1,026.4 | 1,312.6 | 1,418.9 |
| Trace on | 795.2 | 994.9 | 1,145.3 | 1,400.8 |

Each statistic is the median of the three run-level statistics. The traced and untraced distributions give context for the measured fixture. Three pairs on one machine do not establish the cost of tracing.

The table below ranks specific operations by median per-run mean exclusive time per workload frame. The analysis assigns each exported interval on the workload thread to its deepest recorded scope, then sums by frame. This prevents a parent scope and its measured child from receiving the same time. Setup and outer wrappers are excluded from this operation ranking.

| Rank | Operation | Mean µs/frame | P95 µs/frame | P99 µs/frame | Run mean range µs |
| --- | --- | ---: | ---: | ---: | ---: |
| 1 | Mode reduction | 65.3 | 78.2 | 85.3 | 64.9–66.5 |
| 2 | Particle prediction | 56.0 | 117.8 | 133.8 | 55.8–56.8 |
| 3 | Candidate state staging and copy | 54.2 | 76.1 | 136.2 | 54.0–60.2 |
| 4 | Negative coverage | 39.7 | 44.7 | 49.2 | 39.5–40.4 |
| 5 | Physical coverage capture | 34.3 | 64.6 | 70.2 | 33.9–35.1 |

Reappearance was close behind physical capture at 34.1 µs/frame. Core Update wrapper self time was the largest residual at 197.3 µs/frame, followed by 48.7 µs/frame in host Update self time and 40.7 µs/frame outside recorded operations. These buckets also contain dispatch, timestamp collection, and trace bookkeeping. Separate those costs before assigning the core residual to an algorithm.

The fresh portable mixed workload measured 287.0 µs mean and 455.7 µs P99 per frame. Anonymous dense measured 704.8 µs mean and 849.1 µs P99 with 1,957,376 association visits and 1,865,072 particle work units across 120 frames. Pool saturation measured 205.5 µs mean and 245.6 µs P99 with 23,041 fallbacks. Each number is the median of three Release runs. The other portable cases and phase measurements are in the raw benchmark CSVs.

## Ten optimization experiments

1. **Reuse unchanged modes.** Track particle position, weight, and membership revisions per track. Reuse an existing mode result when none changed, and invalidate it on reseeding, reweighting, motion, or revision changes. Measure mode publications avoided and exact mode replay.
2. **Aggregate modes by node with prepared scratch.** Replace repeated linear group searches and the full group sort with keyed accumulation and bounded top-four selection. Preserve original summation order, deterministic ties, and the disconnected-region quota. Measure dense and mixed mode scope time.
3. **Cache ordered adjacency in the immutable Recast snapshot.** Reuse validated neighbour lists within a revision for shapes whose contract permits it. Include a committed destination in the lookup and retain the generic provider path. Measure physical neighbour queries and protect blocked, unknown, and changed-revision behavior.
4. **Schedule particle prediction from due tracks.** Maintain stable, bounded due-track indices to avoid scanning every slot each frame, then keep the existing slot-order budget policy and random draws for due work. Measure mixed prediction P99 and exercise exact-cadence deferral.
5. **Copy occupied particle blocks only.** Stage live blocks and ownership changes instead of the entire prepared array on each update. Start with low-occupancy and far-tier tests. Verify rollback, generation reuse and immutable output views with the allocation-failure fixtures.
6. **Compact and index retained evidence.** Keep bounded records for the immutable key, time, payload integrity and raw Vision key. Use a deterministic prepared index for lookups and an expiry structure for pruning. Measure copy bytes, staging and evidence admission while checking replay and retry semantics.
7. **Index coverage by revision, node and region.** Use stable candidate buckets to avoid testing irrelevant particles and coverage rows. Preserve wildcard samples, key order and work-budget admission. Verify the same coverage mass and exactly-once behavior on the two-path fixture.
8. **Reject empty reappearance work before scanning particles.** Build a cheap per-frame view summary and skip the scan when no current stream and epoch contains both occluded and observed coverage. Keep the existing physical next-step and contradiction checks for eligible views.
9. **Reuse identical physical probe results within an observation phase.** Key the solve by world, pinned revision, endpoints, collision context, and Foliage snapshot. Preserve each listener’s distinct event identity and absence authorization. The current fixture repeats geometry across listeners. Measure hit rate with both shared and unique origins before estimating a production benefit.
10. **Add a conservative association broadphase for dense crowds.** Use prepared spatial bins to collect plausible candidates before likelihood scoring, with an ordered fallback for wide Hearing wedges and exceptional gates. Start with the dense case and preserve the winning handle, tie order, and canonical replay.

Start with ideas 1, 3, and 5, which target the three largest named scopes. Use the same mixed captures plus the dense and pool-saturation cases, and require exact replay and zero steady-state allocations for each change.

## Captures and reproduction

Build Development Editor with `NEXUSBELIEFS_INSIGHTS=1` and `-NoUBTMakefiles`. Run the matched pairs with the capture runner and export CPU events with thread, start, end and depth. The workload-frame event supplies the aggregation boundary.

- [Capture 1](C:/Users/xeuse/AppData/Local/Temp/NexusBeliefs-AI13-replay/verification/hotspots-1/beliefs.utrace) · [Capture 2](C:/Users/xeuse/AppData/Local/Temp/NexusBeliefs-AI13-replay/verification/hotspots-2/beliefs.utrace) · [Capture 3](C:/Users/xeuse/AppData/Local/Temp/NexusBeliefs-AI13-replay/verification/hotspots-3/beliefs.utrace)
- [Exclusive timing table](C:/Users/xeuse/AppData/Local/Temp/NexusBeliefs-AI13-replay/verification/hotspots-exclusive.csv) · [Capture runner](C:/Users/xeuse/AppData/Local/Temp/NexusBeliefs-AI13-replay/capture-hotspot-pair.ps1) · [Event analyzer](C:/Users/xeuse/AppData/Local/Temp/NexusBeliefs-AI13-replay/analyze-hotspots.py)
- [Portable run 1](C:/Users/xeuse/AppData/Local/Temp/NexusBeliefs-AI13-replay/verification/hotspots-portable/synthetic-1.csv) · [Portable run 2](C:/Users/xeuse/AppData/Local/Temp/NexusBeliefs-AI13-replay/verification/hotspots-portable/synthetic-2.csv) · [Portable run 3](C:/Users/xeuse/AppData/Local/Temp/NexusBeliefs-AI13-replay/verification/hotspots-portable/synthetic-3.csv)
