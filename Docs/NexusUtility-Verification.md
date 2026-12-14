# NexusUtility verification

Roadmap item 19 is implemented on `AI-14`. The branch started at `e754b4dfbf2715db881ac027fef07b85473b54cd`. The current checkout was used directly. Verification artifacts and generated Unreal packages are in a disposable host outside the source checkout.

## Commits and static review

| Checkpoint and commit | Scope and review disposition |
| --- | --- |
| 1 · `556e7ea09934950cde28b482ad4d1720b5993161` | Portable harness, replay and allocation measurements. Prepared storage uses checked preflight and fallible buffers. Recovery tests retain the previous profile and caller output. |
| 2 · `52411003c1630b145a95213907c04262c98323e9` | Authorable profile, canonical versioned bytes, sealed Blackboard and Condition VM gates. Review added length checks before allocating from archives, native and authoring count preflight, and validated-only lease construction. Malformed empty cooked reloads preserve the active revision. Empty transaction data can restore an initially unpublished asset. |
| 3 · `638e8076c51d22fd197fd915144fb69934bad109` | World scheduler admission, own-body/target inputs and HFSM transition. Review retained target generations across empty frames and pruning, applied expiry before selecting four targets, staged schema inputs until successful adoption, and used authoritative target liveness during rollback. It also checked thread and world lifetime, wake coalescing, and retries after temporary input incompatibility. |
| 4 · `c44df8d8aebe664749faee29e5e7976bab85326b` | Typed deterministic fixtures, strict qualified rank prefix, same-rank margins, and headless commandlet. Review preserved the incumbent's original target generation and made `-All` discovery include derived fixture classes. |
| 5 · `8ea27f66908d30ae7d807fd21f4574617e9efc5b` | Bounded fitting and transactional Apply. Review required real evaluator endpoint probes, exact float threshold handling and fixed-score ordering, qualified conflict subsets, and post-`Modify` source checks. Tightened numeric constraints are used for search. Only the relaxed necessary model supports an infeasibility finding. |
| 6 · `4350405e35b30cd7a46a3163d5c2f785365f506c` | Editor toolkit, cooked curve inspection, editable preview and owned live replay. Opening profile and fixture assets together exposed the engine's inherited `EditingObjects.Num() == 1` assertion. Toolkit title and tooltip now use the profile explicitly. NullRHI closing a generic window reproduced `GenericWindow.cpp:113`; both asset definitions now decline Edit before native window creation. Review pinned fit evidence across synchronous callbacks and kept surviving absolute cooldown deadlines in editable capture previews, including when a recook disables future cooldowns. Strict CI fixtures keep their authoring validation. |

Frozen diff evidence is in `checkpoint*.diff` in the verification directory. New expected-input rejection, revision lifetime and state rollback cases are covered by the [editor capture tests](../Source/NexusAITests/Private/Utility/UtilityEditorCaptureTest.cpp), [weight fitting tests](../Source/NexusAITests/Private/Utility/UtilityWeightFitterTest.cpp) and [profile asset tests](../Source/NexusAITests/Private/Utility/UtilityProfileAssetTest.cpp).

## Reproduce the checks

Commands below use PowerShell in the verification directory. The checked-in test source and CMake definitions accompany the code. The scripts, archived builds, generated assets, captures and reports are local verification artifacts. On another machine, substitute that machine's checkout, sample project and UE 5.7 paths when creating the scratch host.

```powershell
$Scratch = 'C:/Users/xeuse/AppData/Local/Temp/NexusUtility-verification'
Set-Location $Scratch
$Revision = '4350405e35b30cd7a46a3163d5c2f785365f506c'
$Selectors = 'NexusAI.Utility+NexusAI.Blackboard+NexusAI.ConditionVM+NexusAI.Scheduler+NexusAI.HFSM+NexusAI.Beliefs'

& .\Verify-Portable.ps1 -Suite Utility -BuildName Utility-root
& .\Verify-Portable.ps1 -Suite Utility -BuildName Utility-root-scalar -ForceScalar
& .\Verify-Portable.ps1 -Suite RuntimeSupport -BuildName RuntimeSupport-root
& .\Verify-Utility-ReplayAndBench.ps1 -Tag AI-14-final -Pairs 9

& .\Verify-Unreal.ps1 -Phase Editor
& .\Verify-Unreal.ps1 -Phase Shipping
& .\Verify-Unreal.ps1 -Phase Automation -CaptureName final-native -Selectors $Selectors
& .\Verify-Utility-EditorDemo.ps1 -CaptureName final-rendered -ReuseAssets
& .\Verify-Utility-Fixtures.ps1 -ReuseAssets
& .\Verify-Utility-Cook.ps1 -CaptureName final-fitted-cook -PackagePath /Game/NexusUtilityEditorDemo/UtilityProfile
& .\Verify-Utility-PackagePayload.ps1 -RelativeAsset NexusUtilityEditorDemo/UtilityProfile
& .\Verify-Utility-FinalTrace.ps1 -Revision $Revision
```

On an empty scratch host, run `Verify-Unreal.ps1 -Phase Setup` before the Unreal build and omit `-ReuseAssets` on the first editor demo and fixture runs to create the packages. The paired portable replay and benchmark script also needs the preserved `Utility-baseline/Release/UtilityBenchmark.exe` and `Utility-baseline-Release-replay.bin`. These were captured with the new harness before prepared storage changes. To reproduce the native baseline, run `Build-Baseline.ps1`, then `Verify-Unreal.ps1 -Phase Automation -RunName committed-baseline -CaptureName baseline-regression`. That archive passed all 59 tests for the pre-change Utility, Blackboard, Condition VM, Scheduler and HFSM selection.

The portable script configures [Utility's C++20 standalone harness](../Tests/Standalone/Utility/CMakeLists.txt) with the Visual Studio 18 2026 x64 generator and runs `cmake --build <directory> --config Debug` and `ctest --test-dir <directory> -C Debug --output-on-failure --no-tests=error`, then repeats for Release. Use `-DNEXUSUTILITY_DISABLE_SIMD=ON` for the forced-scalar configuration.

The Unreal wrapper uses UE 5.7.4 and `Build.bat` for `NexusAIExampleEditor Win64 Development` and `NexusAIExample Win64 Shipping`. Its automation calls `UnrealEditor-Cmd.exe` with `-NullRHI`, `-ExecCmds="Automation RunTests <selectors>"`, `-TestExit="Automation Test Queue Empty"` and a JSON report. The rendered editor run uses `-d3d11 -nosound -unattended`, and the headless fixture and cook commandlets use `-NullRHI`. Representative direct commands:

```powershell
$Editor = 'C:/Users/xeuse/Epic Games/UE_5.7/Engine/Binaries/Win64/UnrealEditor-Cmd.exe'
$Project = Join-Path $Scratch 'Host-AI-14/NexusAIExample.uproject'
$Fixture = '/Game/NexusUtilityEditorDemo/UtilityFixtures.UtilityFixtures'

& $Editor $Project -NullRHI -unattended -nop4 -nosplash -run=NexusUtilityFixtures "-Sets=$Fixture" "-Report=$Scratch/demo-fixtures.tsv"
& $Editor $Project -NullRHI -unattended -nop4 -nosplash -run=NexusUtilityFixtures -All
& $Editor $Project -NullRHI -unattended -nop4 -nosplash -run=Cook -TargetPlatform=Windows -Package=/Game/NexusUtilityEditorDemo/UtilityProfile -SkipEditorContent
```

## Acceptance results

- Portable Utility default and forced scalar each passed 4/4 in Debug and Release. RuntimeSupport passed 1/1 in each configuration.
- UE 5.7.4 Development Editor and Win64 Shipping builds passed. Scoped native automation ran 91 tests, with 88 clean passes, three passes with warnings and zero failures. The warnings were `LogCrowdFollowing` missing a `RecastNavMesh` in isolated Beliefs test worlds. See `report-final-native/index.json` and `automation-final-native.log`.
- Headless fixture subprocesses returned `0/0/1/2/1/2` for pass, repeat, expectation failure, invalid input, mixed explicit sets and registry discovery. The two passing reports matched byte for byte. `0` means all passed, `1` means at least one valid fixture failed expectations, and `2` means invalid input. See `fixture-*.log`, `fixture-*.tsv` and the [commandlet](../Source/NexusAIEditor/Private/Utility/NexusUtilityFixturesCommandlet.cpp).
- The Windows cook processed 531 packages, cooking 458 and skipping 73 for the target platform. It reported zero errors and zero warnings. The 674-byte embedded Utility payload matched between the authoring `.uasset` and the Windows cooked `.uexp`. SHA-256 `6db53582d57e3fc44badfd1b2bd68f68628cde225883480fd4757510a3556fb8`. See `final-fitted-cook.log` and `Host-AI-14/Saved/Cooked/Windows/NexusAIExample/Content/NexusUtilityEditorDemo/UtilityProfile.uexp`.
- Final native automation, rendered editor, fixture subprocess and cook logs passed checks for assertion, access violation, exception, critical error, fatal error and ensure markers.

### Replay, limits and failure injection

The baseline tape and final Debug/Release tapes with default SSE2 support and forced scalar are identical. SHA-256 `74684f901c8ba7febcfabf8f0fa4b86645351f48081b150c7a46eaec2df18215`. The [standalone replay test](../Tests/Standalone/Utility/UtilityReplayTest.cpp) covers direct, scalar prepared, full and tail SIMD batches, due/skip/wake and diagnostics. The [preparation](../Tests/Standalone/Utility/UtilityPreparationTest.cpp) and [codec](../Tests/Standalone/Utility/UtilityProfileTest.cpp) tests sweep seven prepare, five cook and five decode allocation sites. They verify unchanged published state and output when allocation fails. Profile bytes are canonical across authored order. Native archive tests also cover invalid size, invalid version and empty-transaction behavior.

| Boundary | Limits |
| --- | --- |
| [General evaluator preparation](../Source/NexusUtility/Public/Utility/Prepared/UtilityPreparationLimits.h) | 256 buckets, 16,384 candidates, 4,096 samples per curve, 4,194,304 referenced samples, 18 MiB preflight budget |
| [Cooked profile](../Source/NexusUtility/Public/Utility/Profile/UtilityProfileLimits.h) | 64 facts, 16 buckets, 64 options, eight gate clauses and five considerations per option, 64 samples per LUT, 256 KiB serialized payload |
| [Scheduler host](../Source/NexusAI/Private/Utility/UtilityWorldState.h) and [runtime evaluator](../Source/NexusAI/Public/Utility/UtilityRuntimeEvaluator.h) | 1,024 registered agents, 64 admissions per tick by default. Target ingress accepts up to 16 per frame, retains up to 256 subject generation marks per registration and sends up to four live targets to evaluation. |
| [Fixture runner](../Source/NexusAIEditor/Public/Utility/UtilityFixtureRunner.h) and [fitter](../Source/NexusAIEditor/Public/Utility/UtilityWeightFitter.h) | CLI up to 64 sets and 128 fixtures per set. Fit up to eight sets, 64 scenarios, 8,192 constraints and 8,000,000 work steps. Branch depth is 64 and conflict reduction checks at most 16 removals. |

## Full editor and live decision flow

The [full-flow test](../Source/NexusAITests/Private/Utility/UtilityEditorFlowTest.cpp) saves and unloads the initial profile, reloads it through Unreal package loading, and opens the real toolkit via the fixture-set asset definition in a rendered process. The headless run explicitly verifies both asset definitions decline to open. The profile preview samples the cooked 64-point LUT and initially selects Rest, failing the fixture that expects Recover. The fit proposal leaves the authoring and running agent unchanged until Apply. Undo and Redo restore both the authored weights and the corresponding active bytes. An invalid weight edit is rejected and leaves the fitted revision active.

The owning body's test provider publishes `Health = 0.75` through `SetOwnBodyFacts` to a component registered in a ticking game world. For profile 710 and fixture set 711, fixture 1, its next admitted tick was 2. HFSM exited Rest 120 on revision `16245209493548982877` and entered Recover 100 on `8491402659373991695`. The frozen frame retained seed 0 and its original profile for exact replay. The rendered process saved the fitted profile. A fresh commandlet process then loaded the saved assets and passed the fixture with winner `100:0`. The fitted weights suppressed the same-rank rival below the activation threshold, so the final report has no comparable same-rank margin. The fit automation covers numeric same-rank margins separately.

The [scheduler smoke test](../Source/NexusAITests/Private/Utility/UtilityLiveDecisionTest.cpp) drives a distinct own-body frame with `Health = 0.25`. It observes a three-logical-tick budget deferral followed by Heal Exit and Rest Enter using revision `8262085879333801483`. Beliefs suites cover adjacent contracts. The live Utility demos use an own-body test producer, and exercise no production Beliefs producer or perception scheduling hookup.

Generated assets reside in `Host-AI-14/Content/NexusUtilityEditorDemo/` under the scratch directory. Object paths are `/Game/NexusUtilityEditorDemo/UtilityProfile.UtilityProfile` and `/Game/NexusUtilityEditorDemo/UtilityFixtures.UtilityFixtures`. Primary logs are `automation-final-rendered.log` and `fixture-final-rendered.log`.

## Performance

### Portable synthetic baseline and final

The [portable benchmark](../Tests/Standalone/Utility/UtilityBenchmark.cpp) runs the same x64 Release workload for nine alternating matched baseline/final pairs on a Ryzen 9 9950X3D under Windows 11. Each row is the median across runs of that run's p50/p95/p99 in microseconds per logical tick. Runs use 100 near agents alone or 100 near and 500 far agents, at 7 Hz and 1 Hz on a 70 Hz simulation clock. Each agent has 20 candidates and up to four considerations per candidate. There are 140 warmup and 560 timed ticks, yielding 5,600 and 9,600 evaluations respectively. Recorded allocation count was zero in each timed run.

| Workload | Baseline evaluator | Final evaluator | Baseline decision phase | Final decision phase |
| --- | ---: | ---: | ---: | ---: |
| Near scalar | 3.0 / 3.7 / 3.8 | 3.0 / 3.7 / 4.6 | 3.2 / 3.9 / 4.0 | 3.2 / 3.9 / 4.8 |
| Near batch | 2.8 / 3.4 / 3.5 | 2.8 / 3.4 / 3.4 | 3.0 / 3.5 / 3.8 | 3.0 / 3.5 / 3.7 |
| Mixed scalar | 5.4 / 6.9 / 7.5 | 5.2 / 6.7 / 7.4 | 6.2 / 7.7 / 8.4 | 6.0 / 7.5 / 8.3 |
| Mixed batch | 4.7 / 5.9 / 6.3 | 4.7 / 6.0 / 6.4 | 5.4 / 6.7 / 7.1 | 5.5 / 6.8 / 7.3 |

The evaluator interval measures the prepared calls. The whole synthetic tick adds due scanning, packet construction and result schedule/checksum bookkeeping. It includes neither the Unreal host nor an HFSM. Zero allocations covers the instrumented C++ allocations in the warmed portable interval, excluding preparation and harness setup. Near scalar p99 rose by 0.8 µs in each interval. Raw pairs are `AI-14-final-baseline-1.csv` through `-9.csv` and `AI-14-final-final-1.csv` through `-9.csv`.

### Unreal live decision workload

The [live workload](../Source/NexusAITests/Private/Utility/UtilityLiveWorkloadTest.cpp) uses actual actors and the world scheduler/HFSM, with deterministic synthetic own-body samples in an isolated game world. It uses the same counts, cadences and warmup and timing windows as the synthetic comparison, with 112,000 or 192,000 candidate rows, zero budget deferrals, and 50,400 or 326,400 cadence waits. The evaluator timer measures the shared cooked evaluator. The whole-decision timer includes the host's scheduling and application work. Zero measured allocations is limited to warmed `NexusRuntimeSupport` allocation attempts during those decision ticks. It does not cover all Unreal allocations, world ticking outside the decision phase, recook, actor spawning, target ingress, editor capture or external providers.

The matched trace uses an archive of the accepted source commit in `Host-final-trace`, built in Development Editor with `NEXUSUTILITY_INSIGHTS=1`. The [compile-time guard](../Source/NexusAI/Private/Utility/UtilityInsights.h) excludes scopes from Shipping. Both processes run under NullRHI, with `-notrace` for one run and `-trace=cpu,frame,bookmark,counters` for the other. Each passed 1/1.

| Workload | Trace state | Evaluator p50 / p95 / p99 µs | Whole decision p50 / p95 / p99 µs |
| --- | --- | ---: | ---: |
| Near | Off | 13.4 / 14.8 / 15.1 | 18.2 / 19.6 / 20.1 |
| Near | On | 13.4 / 14.7 / 15.0 | 18.1 / 19.6 / 20.6 |
| Mixed | Off | 22.6 / 25.4 / 45.2 | 42.4 / 46.0 / 74.7 |
| Mixed | On | 22.3 / 24.8 / 25.4 | 41.7 / 44.7 / 45.8 |

The near trace-on whole-decision p99 was 0.5 µs higher. The mixed trace-off run had a larger tail in both intervals. A single pair gives observed timings and cannot isolate trace overhead from run-to-run variance. The portable and live measurements cover different work.

The timer export `final-insights-on-timers.csv` confirms `NexusUtility_DecisionPhase` in the [world tick](../Source/NexusAI/Private/Utility/NexusUtilityWorldTick.cpp) and `NexusUtility_EvaluateAgent` in the [scheduled decision](../Source/NexusAI/Private/Utility/NexusUtilityAgentDecision.cpp). The trace is `final-insights-on.utrace`. Test logs and reports are `automation-final-insights-{off,on}.log` and `report-final-insights-{off,on}/index.json`.

## Limits of this verification

The checked platform is Win64 with UE 5.7.4 and MSVC. There was no Shipping gameplay smoke or console test. The fitness model only exposes rounded proposals that pass all affected fixtures through the real evaluator, including seeded selection. Search may return capped or unverified for nonlinear selection, float boundaries or work limits. Conflict-subset claims apply to the bounded fit model. The editor keeps one frozen capture per session and projects representable values into editable input. Exact replay keeps the full bounded capture and its immutable profile. The demonstration uses scratch packages. Tactical tile generation, TQS and the production Beliefs hookup are outside this change.
