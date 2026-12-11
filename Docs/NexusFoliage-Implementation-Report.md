# NexusFoliage implementation and verification

AI-12 · December 11, 2026 · Starting AI-11 `cc8553d8768c6c2568a5e3a2e1f6109229b9060a`

NexusFoliage ships a portable C++20 scalar baker, a versioned cooked format, a bounded ellipsoid grid marcher and a replaceable transmittance provider. NexusVision can compose that provider with an independent solid-ray port. Successful samples contribute fractional visibility within the existing sequence, expiry and observation rules. The standalone solid-only behavioral replay matched AI-11 byte for byte.

## Local commit series

| Commit | Scope |
| --- | --- |
| `0b3067c` | Preserve the original implementation plan verbatim |
| `ef7756b` | Portable baker, cooked data, snapshot preparation, grid marcher and analytic fixtures |
| `31bfd3f` | Transmittance tickets, Vision result join and scalar evidence, minimum Unreal Runtime registration and conformance fixtures |
| `b3e6327` | Eight portable workload benchmarks |
| `9b2ae5e` | Unreal host and editor adapters, scoped automation and tracing |

AI-12, local AI-11 and origin/AI-11 all pointed to the same starting commit. The index and tracked worktree were clean. The only initially untracked file was the plan. Each staged diff passed `git diff --cached --check`. The provider checkpoint included plugin registration so its Unreal dependency could build independently. All commits stayed local.

## Static review

The read-only investigator compared the plan against NexusVision, module conventions and the linked references. One implementer owned code, test and benchmark edits. A separate static reviewer inspected each frozen checkpoint and checked the fixes without building or running tests.

| Finding | Resolution |
| --- | --- |
| Fractional cell sizes could classify a face differently across query tiers. | Near and regional traversal share the same represented face calculation. The seam fixture checks the boundary and its adjacent representable coordinate. [Grid index](../Source/NexusFoliage/Private/Foliage/Grid/FoliageGridIndex.cpp#L23) |
| Zero-length crossings spent a cell under reverse traversal. | Charge only positive intervals. The reversed one-cell case fits the same budget. [Cell march](../Source/NexusFoliage/Private/Foliage/March/FoliageCellMarch.cpp#L83) |
| A cooked tile index could be read with a different layout. | Hash and validate the cell size and tile side. Reject layout mismatch during snapshot preparation. Explicit Regional tier success stays distinct from streamed fallback. [Cook layout](../Source/NexusFoliage/Private/Foliage/Cooked/FoliageCookCodec.cpp#L49) |
| A malformed terminal child count could expose old scratch records, and a duplicate or foreign clear result could hold the media ticket open. | Reset complete child destinations before polling. Retain media work only for an expected sequence with one clear solid result. Test undersized writes, excessive counts, unknown status, cancellation, timeout and draining. [Child polling](../Source/NexusVision/Private/Vision/Integration/VisionTransmittanceChildren.cpp#L7) |
| Actual reserved capacities were added without checked debits. | Debit actual vector capacities against the configured byte limits. Extend truth-isolation checks to the new foliage data. [Provider storage](../Source/NexusFoliage/Private/Foliage/Providers/GridTransmittanceState.cpp) · [Join storage](../Source/NexusVision/Private/Vision/Integration/VisionTransmittanceState.cpp) |
| Extreme editor geometry could create invalid texture indices. Shared triangle edges could double-count a leaf card. The source hash omitted the optical centre. | Bound geometry and validate intersections, UVs and mask storage before indexing. Deduplicate shared edge or vertex hits by mesh topology. Hash optical centre and capture inputs. Test a transient mesh with a G8 mask and independently indexed overlapping cards. [Editor sampler](../Source/NexusAIEditor/Private/Foliage/FoliageEditorSampler.cpp) · [Editor bake test](../Source/NexusAIEditor/Private/Foliage/FoliageEditorBakeTest.cpp) |
| The host thread guard and evidence timing needed tighter boundaries. | Check the game thread before host state access. Trace evidence application around the batch apply after child polling and joining. [World adapter](../Source/NexusAI/Private/Perception/Foliage/FoliageWorldAdapter.cpp#L82) · [Vision results](../Source/NexusVision/Private/Vision/Scheduling/VisionResults.cpp#L80) |

The first editor adapter build caught an inconsistent `FMeshDescription` forward declaration and a missing namespace brace. Both compiled after correction. The final profiler fixture publishes a replacement during an outstanding old-revision ticket and checks peak retention of two revisions.

## Portable build and CTest

| Suite | Debug | Release |
| --- | ---: | ---: |
| Foliage | 3/3 | 3/3 |
| Vision | 5/5 | 5/5 |

MSVC 19.51 x64 with strict floating point. The Foliage suite exercises cook determinism and rejection, analytic oracle agreement at `1e-10` absolute transmittance tolerance, tile seams, reversal, overlaps, scaled placements, regional fallback, fields, bright-source attenuation, both provider swaps, fractional stage thresholds, reordered results, supersession, capacity, and acknowledgement of cancellation. Calibrated C++ allocation probes reported zero allocations in prepared query, join and cancellation fixtures. Existing Vision selection, detection, lifetime, allocation and truth-isolation tests still pass. [Portable verification script](<C:/Users/xeuse/AppData/Local/Temp/NexusFoliage-AI12-cc8553d/verify-portable.ps1>)

The replay fixture ran 1,024 frames over all eight body-point limits. It serializes established statuses and counters, observations, transitions, submitted requests, result fields and cancellation calls in order, with floating-point inputs represented by bits. Timing, padding, new ABI fields and reserved bytes are excluded. Both files contain **13,940,160 bytes** with SHA-256 `7ca5410a096481ef038bc07495e8b835eade3a9127bae3fcaeccc0d74aadf031`. `fc.exe /b` reported no differences. The existing solid-only 100-near/500-far benchmark reserved 7,537,216 bytes at AI-11 and 7,597,216 bytes with the new request/result layouts. [Replay source](<C:/Users/xeuse/AppData/Local/Temp/NexusFoliage-AI12-cc8553d/replay-source/VisionParity.cpp>) · [AI-11 replay](<C:/Users/xeuse/AppData/Local/Temp/NexusFoliage-AI12-cc8553d/ai11-replay.bin>) · [AI-12 replay](<C:/Users/xeuse/AppData/Local/Temp/NexusFoliage-AI12-cc8553d/ai12-replay.bin>)

## Unreal Development Editor

UE 5.7.4 Win64 Development Editor built after the portable suites. The combined scope `NexusAI.Foliage+NexusAI.Vision` passed **6/6 in each mode**. Foliage passed EditorBake, ModuleLink, WorldAdapter, and Insights.Workload. Vision passed ModuleLink and Insights.Workload. The host test validates centimetre conversion, loaded and unloaded tiles, retention of the old revision across a successful replacement and adapter-owned teardown. The portable provider test verifies that refusal to publish preserves the active revision. The editor fixture exercises deterministic extraction from a transient engine mesh and texture, plus runtime decode. [Trace-off report](<C:/Users/xeuse/AppData/Local/Temp/NexusFoliage-AI12-cc8553d/unreal-release/report-untraced/index.json>) · [Trace-on report](<C:/Users/xeuse/AppData/Local/Temp/NexusFoliage-AI12-cc8553d/unreal-release/report-traced/index.json>)

## Portable Release workload measurements

AMD Ryzen 9 9950X3D. Three runs of 300 frames per workload at a simulated 16,667 µs cadence. Each timing tuple is the median of the per-run statistics in µs. Worst grid peak is the highest observed frame across all three runs. Idle frames are included. Grid provider measures the synchronous reference media provider with its prepared admission and polling work. Full update includes scripted solid work and the Vision merge. The raw files also report gathering/selection/scheduling, scripted solid, composition overhead, evidence apply and detection separately. [Run 1](<C:/Users/xeuse/AppData/Local/Temp/NexusFoliage-AI12-cc8553d/foliage-benchmark-1.csv>) · [Run 2](<C:/Users/xeuse/AppData/Local/Temp/NexusFoliage-AI12-cc8553d/foliage-benchmark-2.csv>) · [Run 3](<C:/Users/xeuse/AppData/Local/Temp/NexusFoliage-AI12-cc8553d/foliage-benchmark-3.csv>)

| Workload | Grid P50 / P95 / P99 | Grid mean / peak | Worst grid peak | Full P50 / P95 / P99 | Full mean / peak |
| --- | ---: | ---: | ---: | ---: | ---: |
| Empty | 0.00 / 85.80 / 90.50 | 13.32 / 119.30 | 132.20 | 26.40 / 123.80 / 128.50 | 44.10 / 178.10 |
| Sparse | 7.20 / 242.60 / 364.10 | 31.64 / 394.30 | 399.70 | 40.10 / 275.30 / 399.00 | 59.55 / 454.00 |
| Dense | 0.00 / 4410.60 / 4431.00 | 295.08 / 4550.10 | 4659.30 | 24.10 / 4444.90 / 4468.50 | 321.71 / 4586.10 |
| Tile seams | 0.00 / 1760.70 / 1791.90 | 119.33 / 1912.20 | 1921.40 | 24.00 / 1796.30 / 1832.20 | 145.68 / 1947.50 |
| Streamed fallback | 0.00 / 951.70 / 974.20 | 64.57 / 1038.30 | 1038.90 | 24.10 / 987.00 / 1016.10 | 91.15 / 1075.30 |
| Saturated | 0.00 / 231.70 / 238.90 | 16.11 / 303.80 | 340.50 | 47.30 / 302.50 / 316.60 | 69.05 / 380.90 |
| 100 near / 500 far | 0.00 / 5139.70 / 5171.90 | 639.62 / 5208.20 | 5514.00 | 385.70 / 5593.80 / 5657.70 | 1054.83 / 5849.50 |
| Delayed 100 near / 500 far | 454.80 / 5090.30 / 5136.20 | 960.31 / 5192.60 | 5517.60 | 949.40 / 5545.30 / 5651.50 | 1380.31 / 5828.10 |

Against the **800 µs mean / 1,300 µs peak** reference for transmittance, empty, sparse, streamed fallback and saturated met both targets. Dense, tile seams and immediate mixed met the mean target and exceeded the peak target. Delayed mixed exceeded both. Saturation deliberately abandons excess work. The immediate and delayed mixed cases hit the default media budget as well. [Shared-worker target](Reference/16-performance/budgets.md#budget-b-shared-workers-core-time-per-frame)

Work counts were identical across all three runs. Field samples were zero in these scenes and are tested separately. The calibrated allocation probe recorded zero post-prepare allocations across all eight workloads. Peak retained revisions were one during portable runs and two during the Editor publication workload.

| Workload | Cells | Intersections | Fallback | Budget hits and failed results | Stale | Tiles | Snapshot bytes | Bytes per tile with amortized scratch |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| Empty | 283104 | 0 | 0 | 0 | 0 | 2 | 448 | 546676.0 |
| Sparse | 164684 | 196800 | 0 | 0 | 0 | 2 | 4544 | 548724.0 |
| Dense | 130304 | 2288640 | 0 | 0 | 0 | 2 | 48720 | 570812.0 |
| Tile seams | 130304 | 913920 | 0 | 0 | 0 | 18 | 21680 | 61921.3 |
| Streamed fallback | 130304 | 468480 | 8192 | 0 | 0 | 18 | 20480 | 61854.7 |
| Saturated | 10000 | 100160 | 0 | 15759 | 0 | 18 | 34128 | 62612.9 |
| 100 near / 500 far | 897100 | 4763420 | 0 | 7980 | 0 | 10 | 21424 | 111432.8 |
| Delayed 100 near / 500 far | 1208900 | 7262420 | 0 | 7980 | 24600 | 10 | 21424 | 111432.8 |

Provider scratch and retained ticket storage used 396,464 reported bytes. Vision join storage used 696,440 reported bytes. The mixed snapshot used 21,424 bytes across ten tiles, or 2,142.4 bytes per tile before shared scratch. Procedural build scratch reported zero heap bytes. The accounting includes reserved vector storage and excludes allocator and shared-pointer control-block overhead. The reference ~300 KB per tile covers all tactical data. Amortizing fixed query and join scratch over two tiles produces the high values in the smallest scenes. [Tile memory target](Reference/02-perception/vision-foliage-density.md#budgets)

Portable synthetic bake and holdout diagnostics took 0.3–4.8 µs per fixture. Snapshot builds ranged from 8.8–152.5 µs. Synthetic holdout mean absolute error was 0.00567 and maximum was 0.01000 against the fixture's 0.02 tolerance. The separate transient editor card fixture reported holdout mean absolute error 0.26352 and maximum 0.51542. Its acceptance checks exercise extraction and serialization, with fitted accuracy dependent on the asset and authored shape.

The delayed mixed run recorded 24,600 stale results, 15 backpressure frames, and 1,500 missed engaged deadlines. The immediate mixed run recorded zero in those three counters. Existing per-point latest-sequence admission stays in effect.

## Unreal Insights measurements

Identical 180-frame 100-near/500-far workloads, each with 38,800 scheduled rays, 484,400 visited cells, 988,800 intersections, 38,800 fallback samples, zero failed or stale results, and two peak retained revisions. Whole-update values below come from the same internal timer across both trace modes. A single capture per mode shows the observed runtime difference. [Trace-off log](<C:/Users/xeuse/AppData/Local/Temp/NexusFoliage-AI12-cc8553d/unreal-release/automation-untraced.log>) · [Trace-on log](<C:/Users/xeuse/AppData/Local/Temp/NexusFoliage-AI12-cc8553d/unreal-release/automation-traced.log>)

| Mode | P50 µs | P95 µs | P99 µs | Mean µs | Max µs |
| --- | ---: | ---: | ---: | ---: | ---: |
| Tracing off | 338.90 | 2807.50 | 2994.30 | 657.40 | 3052.60 |
| Tracing on | 441.90 | 2830.00 | 3266.80 | 736.24 | 3459.60 |

Traced stage values sum scope durations inside each of the 180 mixed frames. Inactive frames contribute zero. Media admission includes grid traversal. Solid submit and poll use the scripted port. The scalar grid met the per-frame average target and exceeded the peak target in the traced Editor workload. [Insights capture](<C:/Users/xeuse/AppData/Local/Temp/NexusFoliage-AI12-cc8553d/unreal-release/foliage.utrace>) · [Mixed-frame scopes](<C:/Users/xeuse/AppData/Local/Temp/NexusFoliage-AI12-cc8553d/unreal-release/mixed-frame-timing.csv>) · [All scoped events](<C:/Users/xeuse/AppData/Local/Temp/NexusFoliage-AI12-cc8553d/unreal-release/timing.csv>) · [Counters](<C:/Users/xeuse/AppData/Local/Temp/NexusFoliage-AI12-cc8553d/unreal-release/counters.csv>)

| Scope | P50 µs | P95 µs | P99 µs | Mean µs | Max µs |
| --- | ---: | ---: | ---: | ---: | ---: |
| Snapshot publication | 0 | 0 | 0 | 0.001 | 0.2 |
| Scripted solid submit | 0 | 1.8 | 2.5 | 0.244 | 2.7 |
| Scripted solid poll | 0 | 20.2 | 29.5 | 3.145 | 29.9 |
| Media admission | 0 | 2417.9 | 2720.1 | 284.459 | 2761.3 |
| Grid traversal | 0 | 2405.4 | 2705.4 | 282.654 | 2745.0 |
| Media poll | 0 | 3.0 | 4.0 | 0.470 | 4.5 |
| Result join | 0 | 74.8 | 96.9 | 11.523 | 97.6 |
| Evidence application | 0 | 23.0 | 29.8 | 3.365 | 29.8 |

## Verification commands

Run from the plugin root. The scripts use an external output directory.

```powershell
$evidence = "$env:TEMP\NexusFoliage-AI12-cc8553d"
& "$evidence\verify-portable.ps1"
& "$evidence\verify-unreal.ps1"
& "$evidence\summarize-insights.ps1"
& "$evidence\run-benchmark.ps1"
& "$evidence\export-mixed-insights.ps1"
```

The portable script configures both suites with `cmake -G 'Visual Studio 18 2026' -A x64`, runs `cmake --build --config Debug` and `Release`, and runs `ctest -C <config> --output-on-failure --no-tests=error`. The AI-11 replay was linked against its untouched Release library before changes. The script links the same serializer against the AI-12 Release library and uses `fc.exe /b` for the final comparison. The Unreal script calls `Build.bat NexusAIExampleEditor Win64 Development -NoHotReloadFromIDE -WaitMutex -NoUBTMakefiles` with the project path. It runs `UnrealEditor-Cmd.exe` with `Automation RunTests NexusAI.Foliage+NexusAI.Vision`, `-NullRHI`, and either `-notrace` or `-trace=cpu,frame,bookmark,counters`. It exports timing and counters with Unreal Insights. [Unreal verification script](<C:/Users/xeuse/AppData/Local/Temp/NexusFoliage-AI12-cc8553d/verify-unreal.ps1>) · [Benchmark script](<C:/Users/xeuse/AppData/Local/Temp/NexusFoliage-AI12-cc8553d/run-benchmark.ps1>) · [Mixed-frame export script](<C:/Users/xeuse/AppData/Local/Temp/NexusFoliage-AI12-cc8553d/export-mixed-insights.ps1>)

## Remaining limits

- Bake quality evidence uses analytic synthetic holdout samples and a transient Unreal card mesh. The project has no captured reference bush to validate perceptual accuracy against shipped foliage. The scalar shape is an authored ellipsoid with an optional low/high split. The editor adapter supports explicit slot constant coverage and G8 or BGRA source masks.
- The host owns the publication phase, paired solid-world inputs, world streaming and ticket shutdown. The current automation exercises adapter-managed loading, publication and teardown in the Editor. Gameplay-level UWorld ownership and real hazard feeds remain integration work.
- The reference provider executes synchronously on its owner thread. The port allows asynchronous implementations. Timings are local scalar and scripted-solid measurements. Live Chaos and Box3D drivers were outside this verification.
- Dense and seam-heavy traversal can exceed the reference peak. The current design bounds work and rejects incomplete evidence, with a conservative preparation cap on placement AABB enumeration. The mixed delayed data documents supersession without changing scheduling policy.
