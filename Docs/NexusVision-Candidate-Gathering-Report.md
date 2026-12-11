# NexusVision candidate gathering optimization

AI-11 · December 11, 2026 · Baseline `d8f5536`

The 100-near/500-far case reduced portable gathering P99 from **444.9 to 180.0 µs (59.5%)** and whole-update P99 from **837.1 to 563.6 µs (32.7%)**. Unreal Insights gathering P99 fell from **519.7 to 249.8 µs (51.9%)**. The baseline and optimized replay outputs matched byte for byte.

## Changes

- `Selection/VisionCandidates.cpp` reuses squared range, squared endpoint tolerance, and squared forward length across candidates in each observer pass. It evaluates only configured body points with set mask bits, in ascending point order.
- `Selection/CandidateView.h` and `VisionStorage.h` carry the observer inputs as local scratch. The optimization adds zero prepared storage.
- `VisionMath.h` and `VisionMath.cpp` make small scalar helpers available for inlining. The original signed cosine expression, multiply and sum order, and inclusive boundaries are preserved.

## Exact parity

Built the baseline library from the clean tracked tree at `d8f5536` before editing, then linked the same Release replay program against each library. The replay exercised 1,024 frames over all eight body-point limits. Inputs included sparse and dense point masks, range and angle boundaries, invalid positions and factors, stale generations, visit overload, engaged ordering, adapter delays and failures, and two-phase shutdown.

The replay explicitly serialized update and shutdown statuses, reserved bytes and all counters, ordered observations and transitions, and submitted rays, poll results, and cancellation calls. Ray floating-point fields were serialized by bit representation. Timing and struct padding were excluded. `fc.exe /b` found no differences across **13,948,352 bytes**. Both files have SHA-256 `a7b60387fbc2a7e7a40aa814f1327a43c8f86ec29f3e3f2ab78ee512a77a6e42`. The six benchmark workloads also matched all reported non-timing metrics in each of the three runs per build.

[Replay source](C:/Users/xeuse/AppData/Local/Temp/NexusVision-Gather-d8f5536/parity/VisionParity.cpp) · [Baseline replay](C:/Users/xeuse/AppData/Local/Temp/NexusVision-Gather-d8f5536/before/replay.bin) · [Optimized replay](C:/Users/xeuse/AppData/Local/Temp/NexusVision-Gather-d8f5536/after/replay.bin)

## Portable Release benchmark

MSVC 19.51 x64 with strict floating point on AMD Ryzen 9 9950X3D. Three runs per build, each with 30 warmup and 300 measured frames per workload at a simulated 16,667 µs cadence. Each cell is the median across runs of the per-run P50/P95/P99 in µs.

| Workload | Gather before | Gather after | Gather P99 reduction | Whole update before | Whole update after |
| --- | ---: | ---: | ---: | ---: | ---: |
| Sparse open | 1.1 / 1.2 / 1.2 | 0.4 / 0.5 / 0.5 | 58.3% | 3.0 / 4.5 / 4.5 | 2.2 / 3.7 / 3.7 |
| Dense crowd | 209.1 / 212.1 / 218.4 | 77.3 / 82.7 / 96.7 | 55.7% | 357.2 / 403.1 / 411.2 | 224.6 / 271.1 / 286.2 |
| Solid occlusion | 33.3 / 33.6 / 37.8 | 12.4 / 12.5 / 16.7 | 55.8% | 66.1 / 99.8 / 101.8 | 43.0 / 77.0 / 77.8 |
| Engaged overload | 83.6 / 86.3 / 98.0 | 30.7 / 33.2 / 36.7 | 62.6% | 241.6 / 262.3 / 281.6 | 184.6 / 203.4 / 214.7 |
| Delayed/backpressure | 44.4 / 46.7 / 48.1 | 16.1 / 16.2 / 20.8 | 56.8% | 111.7 / 122.2 / 132.6 | 82.1 / 91.5 / 96.2 |
| 100 near / 500 far | 420.2 / 428.6 / 444.9 | 158.5 / 161.6 / 180.0 | 59.5% | 700.3 / 767.2 / 837.1 | 421.1 / 492.8 / 563.6 |

The 100-near/500-far case by stage follows. Ray core combines scheduling, submission handoff, and result application. The scripted adapter is measured separately.

| Stage | Before P50/P95/P99 (µs) | After P50/P95/P99 (µs) |
| --- | ---: | ---: |
| Gather | 420.2 / 428.6 / 444.9 | 158.5 / 161.6 / 180.0 |
| Select | 169.1 / 176.2 / 183.3 | 151.7 / 158.3 / 174.1 |
| Schedule | 1.4 / 45.7 / 102.9 | 1.5 / 46.9 / 108.5 |
| Submit | 0.0 / 3.9 / 7.1 | 0.0 / 4.0 / 7.0 |
| Apply | 0.1 / 21.3 / 22.5 | 0.1 / 20.2 / 21.3 |
| Detect | 88.4 / 110.0 / 123.0 | 90.4 / 112.4 / 129.3 |
| Scripted adapter | 0.2 / 3.8 / 4.0 | 0.2 / 3.7 / 4.1 |
| Ray core | 13.0 / 53.8 / 129.2 | 12.4 / 51.2 / 133.9 |
| Whole update | 700.3 / 767.2 / 837.1 | 421.1 / 492.8 / 563.6 |

Work totals below cover one 300-frame measured run. They were identical across builds and repetitions.

| Workload | Reserved bytes | Allocations | Visits | Candidate deferrals | Rays scheduled | Rays deferred | Missed deadlines | Missed engaged | Max in flight |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| Sparse open | 212,736 | 0 | 9,600 | 0 | 3,136 | 0 | 0 | 0 | 1 |
| Dense crowd | 2,882,816 | 0 | 1,800,000 | 120,000 | 88,200 | 0 | 0 | 0 | 1 |
| Solid occlusion | 1,657,536 | 0 | 288,000 | 0 | 19,200 | 0 | 0 | 0 | 1 |
| Engaged overload | 2,158,816 | 0 | 720,000 | 0 | 120,000 | 510,000 | 125,000 | 125,000 | 1 |
| Delayed/backpressure | 1,160,576 | 0 | 384,000 | 0 | 28,800 | 236,760 | 53,100 | 53,100 | 2 |
| 100 near / 500 far | 7,537,216 | 0 | 3,600,000 | 0 | 133,600 | 6,800 | 5,800 | 0 | 1 |

[Baseline output, run 1](C:/Users/xeuse/AppData/Local/Temp/NexusVision-Gather-d8f5536/before/benchmark-1.txt) · [Optimized output, run 1](C:/Users/xeuse/AppData/Local/Temp/NexusVision-Gather-d8f5536/after/benchmark-1.txt)

## Unreal Insights

UE 5.7 Development Editor used the same 180-frame 100-near/500-far automation workload in each run. Each variant visited 2,160,000 candidates, scheduled 72,400 rays, deferred 8,600 rays, and reserved 7,537,216 bytes. Whole scripted workload time was 118.609 → 66.546 ms with tracing off and 122.365 → 66.972 ms with tracing on. Each configuration was captured once.

Timing scope percentiles below are inclusive and include both scoped automation tests. The event count matched for each scope. Both captures registered the same seven NexusVision counters. Scripted adapter timing describes automation, and live physics driver performance remains unmeasured.

| Scope | Events per build | Before P50/P95/P99 (µs) | After P50/P95/P99 (µs) |
| --- | ---: | ---: | ---: |
| AdvanceDetection | 184 | 24.5 / 47.9 / 72.0 | 24.8 / 40.1 / 52.3 |
| GatherCandidates | 184 | 410.8 / 454.1 / 519.7 | 131.2 / 162.9 / 249.8 |
| SelectCandidates | 184 | 170.9 / 264.2 / 284.2 | 151.7 / 188.8 / 243.4 |
| ApplyResults | 186 | 0.1 / 22.6 / 32.4 | 0.1 / 21.0 / 22.9 |
| PublishDetection | 184 | 24.2 / 38.8 / 42.6 | 24.5 / 34.1 / 44.7 |
| PlanRays | 184 | 1.5 / 10.1 / 18.0 | 1.5 / 11.4 / 25.1 |
| SubmitRays | 184 | 0.1 / 56.9 / 133.7 | 0.1 / 52.4 / 104.3 |
| RankRays | 60 | 30.9 / 91.9 / 150.0 | 32.0 / 80.6 / 118.4 |
| AdapterSubmit | 60 | 1.1 / 1.6 / 3.8 | 1.1 / 1.3 / 1.7 |
| AdapterPoll | 60 | 0.4 / 0.7 / 1.5 | 0.3 / 0.6 / 0.8 |

[Baseline capture](C:/Users/xeuse/AppData/Local/Temp/NexusVision-Gather-d8f5536/before/vision.utrace) · [Optimized capture](C:/Users/xeuse/AppData/Local/Temp/NexusVision-Gather-d8f5536/after/vision.utrace) · [Baseline timing CSV](C:/Users/xeuse/AppData/Local/Temp/NexusVision-Gather-d8f5536/before/timing.csv) · [Optimized timing CSV](C:/Users/xeuse/AppData/Local/Temp/NexusVision-Gather-d8f5536/after/timing.csv)

## Verification

| Check | Baseline | Optimized |
| --- | --- | --- |
| Portable Debug build and CTest | 5/5 passed | 5/5 passed |
| Portable Release build and CTest | 5/5 passed | 5/5 passed |
| Unreal Development Editor build and scoped automation, tracing off | 2/2 passed | 2/2 passed |
| Unreal Development Editor build and scoped automation, tracing on | 2/2 passed | 2/2 passed |
| Exact ordered replay | 13,948,352 bytes | Byte-identical |
| Benchmark and Insights export | 3 runs and 1 trace | 3 runs and 1 trace |

The optimized files passed clang-format verification and `git diff --check`. The portable builds reported MSBuild warning `MSB8029` for temporary build directories.

[Verification commands](C:/Users/xeuse/AppData/Local/Temp/NexusVision-Gather-d8f5536/verify.ps1) · [Replay build commands](C:/Users/xeuse/AppData/Local/Temp/NexusVision-Gather-d8f5536/parity.ps1) · [Insights percentile script](C:/Users/xeuse/AppData/Local/Temp/NexusVision-Gather-d8f5536/summarize.ps1)
