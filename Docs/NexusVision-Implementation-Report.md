# NexusVision implementation and verification

AI-11 · verified code tip `6dd4109c9dad9147a1cc1719929f2daa0ce89a93` · December 10, 2026

The scoped implementation series starts at `6eda3ad45c01e4a60c4222ff81cf844bb8a13b02`. The [implementation plan](NexusVision-Implementation-Plan.md) remains untracked. The report commit followed benchmarking and contains documentation only.

## Scoped commit series

| Commit | Subject | Scope |
| --- | --- | --- |
| `b2bba0e` | AI-11 Define portable vision contracts | Public C++20 headers |
| `0ac00d7` | AI-11 Add scalar vision runtime | Runtime sources, plugin registration, core CMake target |
| `41d4fa2` | AI-11 Add scripted vision fixtures | Scripted adapter and geometry fixtures |
| `71203b5` | AI-11 Test vision selection and detection | Selection and detection CTests |
| `6fc3636` | AI-11 Test vision ticket lifetime and allocations | Async ownership and allocation CTests |
| `6408a05` | AI-11 Check vision truth isolation | Standalone truth isolation CTest |
| `b705351` | AI-11 Benchmark portable vision workloads | Release benchmark executable and scenarios |
| `da4a05c` | AI-11 Verify Unreal vision module linkage | NexusAITests dependency and cross-module smoke test |
| `6dd4109` | AI-11 Add Unreal vision profiling workload | Matched traced and untraced Editor workload |

Each staged diff passed `git diff --cached --check`. The builds, tests, and measurements below were rerun after the nine code commits.

## Checkpoints

- [x] Registered the C++20 scalar runtime and verified cross-module exports from NexusAITests. Prepared storage atomically and bounded retained pairs, candidate visits, rays per frame, and outstanding batches.
- [x] Added deterministic candidate ranking and admission, a frame-wide ray cap, an engaged reserve, and deferral and missed-deadline diagnostics.
- [x] Implemented the copied async ray port and scripted adapter. Verified endpoint tolerance, self and target filtering, start-inside behavior, cancellations, delayed and reordered responses, and generation reuse.
- [x] Added per-point evidence, expiry, weighted visibility, elapsed-time detection, hysteresis, and recognition gates. Observation headers expose opaque IDs, audience routing, stage, and freshness.
- [x] Verified exact FOV and stage boundaries, deterministic ties against an independent full sort, detection timing across update rates, and zero post-prepare allocations during steady state, churn, capacity, and backpressure.
- [x] Built and ran portable Debug and Release before Unreal Development Editor. Ran scoped Unreal automation in both trace modes and captured Unreal Insights scopes and counters.

The host provides one complete frame for each strictly increasing ID and owns candidate span order. Candidate visits favor the engaged input before ordinary nearby input. A pair skipped at the visit cap can be retired and reacquired. Adapters copy submitted requests and the owner drains tickets through shutdown before releasing either participant. Omitted gain factors such as equipment and familiarity use a multiplier of one.

## Static review

| Finding | Resolution |
| --- | --- |
| Unseen engaged pairs could resample chest and head indefinitely. | Keep the rotation after the initial engaged sample. Added a fixture with blocked early points. |
| Refresh phase drift reduced the feasible default engaged rate at 30 Hz. Long gaps and tier changes could miscount missed periods. | Advance on the prior periodic cadence with bounded arithmetic and one refresh per update. Preserve a pending deadline's cadence and clamp faster stage deadlines to promotion time. Added cadence, skip, and promotion fixtures. |
| An upward stage crossing could coincide with the expiry of its supporting evidence. | Recheck visibility and recognition at equality. Added an exact expiry fixture. |
| An unknown poll status could recycle adapter-owned storage. | Request cancellation and retain the slot until a terminal acknowledgement. Added invalid-poll coverage and documented the shutdown requirement. |
| A prior pair can be evicted when its candidate is deferred by the visit cap. | Documented and tested conservative eviction without fabricated evidence. |
| Benchmark omitted selected and active maxima and applied-result age. | Report all three and distinguish result sample age from due-work age. |
| Internal FOV boundary admission assertions could accept the wrong zone. | Test zone-dependent ranking at the exact boundary against a lower-ID competitor just outside it. |

The initial reviewer role ran one extra Debug library build before the role was replaced. The replacement reviewer performed static inspection only, including the follow-up corrections. The traced build first exposed a missing UE 5.7 character-encoding trait include. Adding it inside the profiling guard resolved the failure. Exporting the public methods individually also resolved the initial MSVC DLL-interface warning.

## Verification

| Check | Result |
| --- | --- |
| MSVC 19.51 portable Debug build and CTest | 5/5 passed |
| MSVC 19.51 portable Release build and CTest | 5/5 passed |
| UE 5.7 Win64 Development Editor, tracing disabled | Built and linked. 2/2 `NexusAI.Vision` tests passed. |
| UE 5.7 Win64 Development Editor, tracing enabled | Built and linked. 2/2 `NexusAI.Vision` tests passed. |
| Standalone Release benchmark | All six cases completed with zero allocations after preparation. |
| Unreal Insights export | Ten scoped timers and seven named NexusVision counters captured. |

Commands below use the plugin root and an external output directory.

```powershell
$artifactRoot = Join-Path $env:TEMP 'NexusVision-AI11-commits/verification'
$portable = Join-Path $artifactRoot 'portable'
cmake -S Tests/Standalone/Vision -B $portable -G 'Visual Studio 18 2026' -A x64
cmake --build $portable --config Debug --parallel 8
ctest --test-dir $portable -C Debug --output-on-failure --no-tests=error
cmake --build $portable --config Release --parallel 8
ctest --test-dir $portable -C Release --output-on-failure --no-tests=error

$engine = 'C:/Users/xeuse/Epic Games/UE_5.7/Engine'
$project = 'C:/Users/xeuse/repos/NexusAIExample/NexusAIExample.uproject'
$editor = Join-Path $engine 'Binaries/Win64/UnrealEditor-Cmd.exe'
$env:NEXUSATTENTION_INSIGHTS = '0'
$env:NEXUSSTIMULUSBUS_INSIGHTS = '0'
$env:NEXUSVISION_INSIGHTS = '0'
& "$engine/Build/BatchFiles/Build.bat" NexusAIExampleEditor Win64 Development "-Project=$project" -NoHotReloadFromIDE -WaitMutex -NoUBTMakefiles
& $editor $project '-ExecCmds=Automation RunTests NexusAI.Vision' '-TestExit=Automation Test Queue Empty' -unattended -nop4 -nosplash -NullRHI -NoSound -notrace

$env:NEXUSVISION_INSIGHTS = '1'
& "$engine/Build/BatchFiles/Build.bat" NexusAIExampleEditor Win64 Development "-Project=$project" -NoHotReloadFromIDE -WaitMutex -NoUBTMakefiles
$trace = Join-Path $artifactRoot 'Vision-Automation.utrace'
& $editor $project '-ExecCmds=Automation RunTests NexusAI.Vision' '-TestExit=Automation Test Queue Empty' -unattended -nop4 -nosplash -NullRHI -NoSound '-trace=cpu,frame,bookmark,counters' "-tracefile=$trace"

& "$portable/Release/VisionBenchmark.exe"
```

The two Unreal tests are `NexusAI.Vision.ModuleLink` and `NexusAI.Vision.Insights.Workload`. Portable CTest covers selection, asynchronous behavior, detection, allocations, and truth isolation. MSBuild reported `MSB8029` because the portable build used the temporary directory.

## Portable Release benchmark

AMD Ryzen 9 9950X3D, MSVC x64 Release. Each case used 30 warmup frames and 300 measured frames at a simulated 16,667 µs cadence. Timings are wall-clock µs per frame as P50/P95/P99. Ray core sums scheduling, submission handoff, and result application per frame. Adapter execution is measured separately.

| Workload | Gather | Select | Schedule | Submit | Apply | Detect | Adapter | Ray core | Whole update |
| --- | --- | --- | --- | --- | --- | --- | --- | --- | --- |
| Sparse open | 1.100/1.200/1.200 | 0.600/0.700/0.700 | 0.000/1.300/1.300 | 0.000/0.200/0.300 | 0.000/0.500/0.600 | 0.900/1.000/1.400 | 0.000/0.100/0.100 | 0.100/1.500/1.600 | 2.900/4.400/4.500 |
| Dense crowd | 209.700/214.800/228.700 | 118.500/125.800/154.900 | 0.400/40.100/41.200 | 0.000/3.800/3.900 | 0.000/20.700/21.000 | 25.600/29.600/35.300 | 0.000/3.600/3.700 | 0.500/43.900/45.800 | 359.800/405.800/413.100 |
| Solid occlusion | 33.400/35.300/38.700 | 23.000/24.300/28.000 | 0.200/22.100/22.200 | 0.000/2.300/2.500 | 0.000/12.000/12.300 | 9.100/9.400/13.300 | 0.000/9.800/10.100 | 0.200/24.500/24.700 | 66.300/100.500/103.400 |
| Engaged overload | 83.800/88.000/104.400 | 62.700/69.300/106.100 | 51.200/67.200/74.700 | 2.100/3.400/5.900 | 4.800/5.000/7.200 | 34.200/41.500/59.500 | 1.100/1.200/1.700 | 58.400/75.100/82.900 | 243.900/266.600/345.200 |
| Delayed/backpressure | 44.300/45.900/47.300 | 28.600/30.900/35.600 | 23.600/26.700/29.000 | 0.900/1.800/2.100 | 0.100/7.500/7.700 | 14.300/18.000/19.800 | 0.100/1.700/1.800 | 24.500/31.600/34.500 | 112.300/122.600/128.800 |
| 100 near / 500 far | 422.000/430.300/460.500 | 168.800/175.100/191.700 | 1.400/46.300/106.500 | 0.000/4.000/6.700 | 0.100/21.200/23.400 | 89.100/113.800/125.300 | 0.200/3.800/4.800 | 12.900/50.900/132.300 | 703.500/772.100/846.700 |

Totals cover measured frames. Maxima and high-water marks are per case.

| Workload | Reserved bytes | Allocations | Visits | Max visits/frame | Candidate deferrals | Max selected | Max active | Max applied age (µs) |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| Sparse open | 212,736 | 0 | 9,600 | 32 | 0 | 32 | 32 | 16,667 |
| Dense crowd | 2,882,816 | 0 | 1,800,000 | 6,000 | 120,000 | 900 | 900 | 16,667 |
| Solid occlusion | 1,657,536 | 0 | 288,000 | 960 | 0 | 480 | 480 | 16,667 |
| Engaged overload | 2,158,816 | 0 | 720,000 | 2,400 | 0 | 1,200 | 1,200 | 16,667 |
| Delayed/backpressure | 1,160,576 | 0 | 384,000 | 1,280 | 0 | 480 | 480 | 183,337 |
| 100 near / 500 far | 7,537,216 | 0 | 3,600,000 | 12,000 | 0 | 3,200 | 3,200 | 16,667 |

| Workload | Rays scheduled | Rays deferred | Missed deadlines | Missed engaged | Max due age (µs) | Stale results | In-flight high-water | Backpressured frames |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| Sparse open | 3,136 | 0 | 0 | 0 | 94 | 0 | 1 | 0 |
| Dense crowd | 88,200 | 0 | 0 | 0 | 94 | 0 | 1 | 0 |
| Solid occlusion | 19,200 | 0 | 0 | 0 | 105 | 0 | 1 | 0 |
| Engaged overload | 120,000 | 510,000 | 125,000 | 125,000 | 113,354 | 0 | 1 | 0 |
| Delayed/backpressure | 28,800 | 236,760 | 53,100 | 53,100 | 180,070 | 5,520 | 2 | 242 |
| 100 near / 500 far | 133,600 | 6,800 | 5,800 | 0 | 33,425 | 0 | 1 | 0 |

### Reference targets

The reference budgets are 1,500 rays per frame, 200 µs for candidate selection, and 1,200 µs average / 2,000 µs peak for live solid-ray work. The portable mixed case measured 191.7 µs P99 for selection and 460.5 µs P99 for gathering. The largest measured portable ray-core average was 60.4 µs in engaged overload. The largest ray-core peak was 216.8 µs in the 100 near / 500 far case. These two ray-core measures describe orchestration around a scripted adapter. Live solid-ray time remains unmeasured.

## Unreal Insights

The 180-frame scripted 100-near/500-far workload produced identical work totals in both runs. Each run visited 2,160,000 candidates, scheduled 72,400 rays, deferred 8,600 rays, and reserved 7,537,216 bytes. Whole-workload wall time was 116.407 ms with tracing off and 116.737 ms with tracing on. These are single-run totals.

The headless Insights timing export covers both scoped tests. Times are inclusive scope durations in µs. Rank and adapter scopes can be nested within submit or result scopes.

| Scope | Events | P50/P95/P99 (µs) |
| --- | ---: | --- |
| AdvanceDetection | 184 | 25.000 / 32.800 / 42.600 |
| GatherCandidates | 184 | 404.500 / 409.100 / 426.400 |
| SelectCandidates | 184 | 169.800 / 172.900 / 179.400 |
| ApplyResults | 186 | 0.000 / 21.400 / 23.300 |
| PublishDetection | 184 | 24.200 / 24.500 / 26.000 |
| PlanRays | 184 | 1.400 / 9.800 / 16.400 |
| SubmitRays | 184 | 0.000 / 53.800 / 103.400 |
| RankRays | 60 | 32.100 / 78.500 / 112.000 |
| AdapterSubmit | 60 | 1.100 / 1.200 / 1.500 |
| AdapterPoll | 60 | 0.300 / 0.500 / 0.700 |

The trace registered `CandidateVisits`, `RaysScheduled`, `RaysDeferred`, `MissedDeadlines`, `MissedEngagedDeadlines`, `InFlight`, and `InFlightHighWater` under `NexusVision/`. [Unreal Insights capture](C:/Users/xeuse/AppData/Local/Temp/NexusVision-AI11-commits/verification/Vision-Automation.utrace) · [Timing events](C:/Users/xeuse/AppData/Local/Temp/NexusVision-AI11-commits/verification/vision-traced-events.csv) · [Counter names](C:/Users/xeuse/AppData/Local/Temp/NexusVision-AI11-commits/verification/vision-counters-events.csv) · [Benchmark output](C:/Users/xeuse/AppData/Local/Temp/NexusVision-AI11-commits/verification/VisionBenchmark.txt)

## Remaining limitations

Live Unreal and Box3D drivers, gameplay spatial-index hookups, foliage transmittance, belief updates, SIMD, and static ray-cache reuse remain follow-up work. Engine profiling used a scripted adapter. The mixed portable case spent substantially more time gathering than selecting.

## Changed files

`NexusAI.uplugin`, `Source/NexusAITests/NexusAITests.Build.cs`, this report, and the files below.

```text
Source/NexusAITests/Private/Vision/VisionAutomation.cpp
Source/NexusAITests/Private/Vision/VisionAutomationPort.cpp
Source/NexusAITests/Private/Vision/VisionAutomationPort.h
Source/NexusAITests/Private/Vision/VisionInsightsTest.cpp
Source/NexusVision/NexusVision.Build.cs
Source/NexusVision/Private/NexusVisionModule.cpp
Source/NexusVision/Private/Vision/Detection/PointEvidence.h
Source/NexusVision/Private/Vision/Detection/VisPair.h
Source/NexusVision/Private/Vision/Detection/VisionDetection.cpp
Source/NexusVision/Private/Vision/Scheduling/BatchSlot.h
Source/NexusVision/Private/Vision/Scheduling/RayDue.h
Source/NexusVision/Private/Vision/Scheduling/VisionResults.cpp
Source/NexusVision/Private/Vision/Scheduling/VisionScheduling.cpp
Source/NexusVision/Private/Vision/Selection/Candidate.h
Source/NexusVision/Private/Vision/Selection/PairKey.h
Source/NexusVision/Private/Vision/Selection/VisionCandidates.cpp
Source/NexusVision/Private/Vision/Selection/VisionSelection.cpp
Source/NexusVision/Private/Vision/Vision.cpp
Source/NexusVision/Private/Vision/VisionInsights.cpp
Source/NexusVision/Private/Vision/VisionMath.cpp
Source/NexusVision/Private/Vision/VisionMath.h
Source/NexusVision/Private/Vision/VisionStorage.cpp
Source/NexusVision/Private/Vision/VisionStorage.h
Source/NexusVision/Private/Vision/VisionTrace.cpp
Source/NexusVision/Private/Vision/VisionTrace.h
Source/NexusVision/Public/Vision/Data/Enums/VisionPoint.h
Source/NexusVision/Public/Vision/Data/Enums/VisionPollStatus.h
Source/NexusVision/Public/Vision/Data/Enums/VisionPrefilter.h
Source/NexusVision/Public/Vision/Data/Enums/VisionRayOutcome.h
Source/NexusVision/Public/Vision/Data/Enums/VisionStage.h
Source/NexusVision/Public/Vision/Data/Enums/VisionStatus.h
Source/NexusVision/Public/Vision/Data/Enums/VisionSubmitStatus.h
Source/NexusVision/Public/Vision/Data/Enums/VisionTier.h
Source/NexusVision/Public/Vision/Data/Structs/VisionCandidateRef.h
Source/NexusVision/Public/Vision/Data/Structs/VisionCounters.h
Source/NexusVision/Public/Vision/Data/Structs/VisionEntity.h
Source/NexusVision/Public/Vision/Data/Structs/VisionFrame.h
Source/NexusVision/Public/Vision/Data/Structs/VisionLimits.h
Source/NexusVision/Public/Vision/Data/Structs/VisionObservation.h
Source/NexusVision/Public/Vision/Data/Structs/VisionObserver.h
Source/NexusVision/Public/Vision/Data/Structs/VisionPoll.h
Source/NexusVision/Public/Vision/Data/Structs/VisionProfile.h
Source/NexusVision/Public/Vision/Data/Structs/VisionRayRequest.h
Source/NexusVision/Public/Vision/Data/Structs/VisionRayResult.h
Source/NexusVision/Public/Vision/Data/Structs/VisionTarget.h
Source/NexusVision/Public/Vision/Data/Structs/VisionTiming.h
Source/NexusVision/Public/Vision/Data/Structs/VisionTransition.h
Source/NexusVision/Public/Vision/Data/Structs/VisionVector.h
Source/NexusVision/Public/Vision/Vision.h
Source/NexusVision/Public/Vision/VisionApi.h
Source/NexusVision/Public/Vision/VisionRayPort.h
Source/NexusVision/Public/Vision/VisionTypes.h
Tests/Standalone/Vision/Bench/VisionBenchCase.h
Tests/Standalone/Vision/CMakeLists.txt
Tests/Standalone/Vision/CheckVisionIsolation.cmake
Tests/Standalone/Vision/Fixtures/ScriptedRayBatch.h
Tests/Standalone/Vision/Fixtures/ScriptedRayRule.h
Tests/Standalone/Vision/Fixtures/ScriptedVisionRayPort.cpp
Tests/Standalone/Vision/Fixtures/ScriptedVisionRayPort.h
Tests/Standalone/Vision/Fixtures/VisionBox.h
Tests/Standalone/Vision/Fixtures/VisionFixture.cpp
Tests/Standalone/Vision/Fixtures/VisionFixture.h
Tests/Standalone/Vision/Fixtures/VisionScene.cpp
Tests/Standalone/Vision/Fixtures/VisionScene.h
Tests/Standalone/Vision/VisionAllocationTest.cpp
Tests/Standalone/Vision/VisionAsyncTest.cpp
Tests/Standalone/Vision/VisionBenchmark.cpp
Tests/Standalone/Vision/VisionDetectionTest.cpp
Tests/Standalone/Vision/VisionSelectionTest.cpp
```
