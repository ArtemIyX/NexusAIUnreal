# NexusBeliefs verification

Roadmap item 18 on AI-13. Planning baseline `238dd28875907048d3aa9855ee2851fc5e2186f6`. The branch, HEAD, index, and worktree were checked before implementation. The plan was the only untracked file at that baseline, and its content was committed as supplied. [Implementation plan](NexusBeliefs-Implementation-Plan.md)

## Checkpoints

| Commit | Scope |
| --- | --- |
| `fe70522` | Preserve the implementation plan. |
| `4a13b18` | Publish an estimate from accepted Vision ray evidence and localize Hearing to a retained uncertainty wedge. |
| `c39b1ef` | Add bounded portable runtime and track pool with fallible preparation and atomic publication. |
| `f111510` | Add Gaussian filtering, association, stable lifecycle, and replay. |
| `d39c939` | Wire sanitized Vision and Attention evidence into a game-thread host. |
| `ab3c8ef` | Add bounded nav-constrained particles, Gaussian fallback, and copied Recast snapshots. |
| `cffc640` | Apply qualified negative coverage once and publish reachable reappearance estimates. |

The verification checkpoint adds gated timings, workloads, a richer replay tape and this report. Its commit hash is available in the branch history.

## Static review and corrections

The investigator traced upstream payloads and native contracts before implementation. Each frozen checkpoint was built and source-reviewed, then any fixes were reviewed again before its staged diff was committed.

| Checkpoint | Findings addressed |
| --- | --- |
| Evidence | Accept valid cue ordinal zero. Consume position from final Vision observations. Keep the ray endpoint and wedge tied to the accepted sample. |
| Runtime and pool | Canonicalize signed zero before deduplication and publication. Make fallible storage construction explicitly nonthrowing in Unreal builds. Include the tuple dependency directly. |
| Gaussian | Reject the same raw visual key with changed sample time or position. During identity merges, preserve the newest eligible evidence. Age already-lost delayed tracks in the admitting update. |
| Host | Validate same-key Vision rows before the duplicate shortcut. Reject a wrong Vision epoch before touching host clocks or cue queues. Bind a host to one listener and require increasing generations. |
| Particles and Recast | Fence acquisition after native rebuild and incomplete edges. Charge the shared allocation control block. Clear obsolete nav misses when evidence changes the anchor. Preserve modes across disconnected regions. Honor the bounded plausible travel interval during delayed reacquisition. Rescale the conditional neighbour draw after the stay-put decision. |
| Coverage | Require a live physics scene. Test reappearance with a bounded physical step. Reset staged coverage history on a retry from empty active history. Match both sides of a coverage boundary by view and suppress contradictions. Preserve due-but-deferred hypotheses at the exact prediction cadence. |
| Verification | Match the association trace's lexical duration to candidate ranking. Assert actual nav-mode weight changes and replay a delayed Hearing wedge and reordered coverage. Correct a native fixture namespace that prevented the first Editor compile. |

## Reproducing the verification

From the plugin checkout, configure the seven standalone suites, then build each configuration and run CTest before starting Unreal verification. Use a fresh build directory per suite.

```powershell
$standalone = 'C:\Users\xeuse\AppData\Local\Temp\NexusBeliefs-Verification'
foreach ($suite in 'RuntimeSupport','Vision','Hearing','Attention','Foliage','StimulusBus','Beliefs') {
    $build = Join-Path $standalone $suite
    cmake -S "Tests/Standalone/$suite" -B $build -G 'Visual Studio 18 2026' -A x64
    foreach ($configuration in 'Debug','Release') {
        cmake --build $build --config $configuration --parallel 8
        ctest --test-dir $build -C $configuration --output-on-failure --no-tests=error
    }
}
```

MSVC Debug and Release each passed 37/37. Per configuration, RuntimeSupport passed 1, Vision 5, Hearing 8, Attention 6, Foliage 5, StimulusBus 6 and Beliefs 6. The final replay and profiling corrections were followed by another 6/6 in each Beliefs configuration. A separate clang-cl 23.1.3 Release build using Ninja also passed 6/6 for Beliefs. [MSVC standalone logs](<C:/Users/xeuse/AppData/Local/Temp/NexusBeliefs-AI13-replay/verification/final>) [clang-cl runner](<C:/Users/xeuse/AppData/Local/Temp/NexusBeliefs-AI13-replay/verify-clang.cmd>)

```powershell
$clang = Join-Path $standalone 'Beliefs-clang'
cmake -S 'Tests/Standalone/Beliefs' -B $clang -G Ninja -DCMAKE_CXX_COMPILER=clang-cl -DCMAKE_BUILD_TYPE=Release
cmake --build $clang --parallel 8
ctest --test-dir $clang --output-on-failure --no-tests=error
```

The standalone workload executable accepts no arguments. The replay executable takes an optional output path and internally compares canonical bytes before writing the capture.

```powershell
& "$standalone\Beliefs\Release\BeliefsBenchmark.exe"
& "$standalone\Beliefs\Release\BeliefsReplayTest.exe" "$standalone\beliefs-release.bin"
```

Use Unreal Engine 5.7 to build Development Editor and Win64 Shipping.

```powershell
$engine = 'C:\Users\xeuse\Epic Games\UE_5.7'
$project = 'C:\Users\xeuse\repos\NexusAIExample\NexusAIExample.uproject'
$build = "$engine\Engine\Build\BatchFiles\Build.bat"
& $build NexusAIExampleEditor Win64 Development "-Project=$project" -WaitMutex -NoHotReloadFromIDE -NoUBTMakefiles
& $build NexusAIExample Win64 Shipping "-Project=$project" -WaitMutex -NoHotReloadFromIDE -NoUBTMakefiles
$editor = "$engine\Engine\Binaries\Win64\UnrealEditor-Cmd.exe"
foreach ($scope in 'Beliefs','Vision','Hearing','Attention','Foliage') {
    & $editor $project -NullRHI -unattended -nop4 -nosplash -notrace -stdout -FullStdOutLogOutput `
        "-ExecCmds=Automation RunTests NexusAI.$scope" '-TestExit=Automation Test Queue Empty'
}
```

UE 5.7.4 Development Editor and Win64 Shipping both built successfully. Scoped NullRHI automation passed 15/15 across Beliefs 7, Vision 2, Hearing 1, Attention 1 and Foliage 4. Three transient worlds emitted the `UCrowdManager` initialization warning before Recast existed. Their tests subsequently built Recast and passed. Shipping compile responses confirmed disabled exceptions. A Shipping build with `NEXUSBELIEFS_INSIGHTS=1` still generated scope flag zero. UE 5.7 enables C++ exceptions globally for its normal Editor target. The plugin's portable standalone configurations and Shipping target use exceptions disabled, and the runtime uses explicit fallible paths in all configurations. The default trace-off Development Editor build was restored after capture. [Saved compiler responses and definitions](<C:/Users/xeuse/AppData/Local/Temp/NexusBeliefs-AI13-replay/verification/compile-settings>) [Build and automation logs](<C:/Users/xeuse/AppData/Local/Temp/NexusBeliefs-AI13-replay/verification/final-fix>) [Verification runner](<C:/Users/xeuse/AppData/Local/Temp/NexusBeliefs-AI13-replay/verify.ps1>)

For the trace build, set `NEXUSBELIEFS_INSIGHTS=1` in the build environment and pass `-NoUBTMakefiles` to the Development Editor build. Run `NexusAI.Beliefs.Insights.Workload` twice on that executable. Pass `-notrace` first and `-trace=cpu,frame,bookmark,counters -tracefile=<absolute path>` for the capture. The developer opt-in is evaluated by UBT in the runtime and host modules. Portable timings use an optional output pointer that a successful update populates synchronously. A failed update preserves caller output.

## Replay and recovery coverage

`NBELG003` records settings and random seed, monotonically increasing update clocks, nav revision, canonical position and delayed Hearing wedge inputs, coverage keys and regions, and the published track, mode, reappearance and transition fields using little-endian scalar encoding. Two runs reverse both evidence and coverage batches before admission and compare the resulting bytes. The fixture checks that a confirmed sample reduces the mass of a native-node particle mode and that the delayed Hearing wedge produces a track without identity. The deterministic unit fixtures separately exercise duplicate and conflicting evidence, lifecycle transitions, missing or replaced navigation, same-sample coverage precedence, and unchanged active state and spans after rejection and allocation failure.

MSVC x64 Debug, MSVC x64 Release and clang-cl x64 Release each produced a 22,840-byte tape. Binary comparisons matched exactly. SHA-256 `dc75a32ecd04fdb1dec4a402614be05bff4f7ac0bae1aaf0fb1c0a073a4ada2d`. [Replay files and comparison logs](<C:/Users/xeuse/AppData/Local/Temp/NexusBeliefs-AI13-replay/verification/final-fix>)

The legacy Vision replay projection from the final source matched the archived `238dd28` baseline byte for byte in all three applicable fixtures. The projection preserves legacy fields while the additive companion carries sanitized position. Hearing and Attention compatibility were exercised by their standalone and Unreal suites.

| Legacy replay fixture | Matching SHA-256 |
| --- | --- |
| Solid only | `7ca5410a096481ef038bc07495e8b835eade3a9127bae3fcaeccc0d74aadf031` |
| Foliage composed | `f8fce9f0121f1ef7667449795b6dcb7add5051bdd5ced2f6e47e41396490be54` |
| Foliage unique | `27c3e58b6a5d8ab076cedf78704b822ba3c1f0aa918aa3dc2f0839d77cdca15c` |

[Legacy replay captures and binary comparisons](<C:/Users/xeuse/AppData/Local/Temp/NexusBeliefs-AI13-replay/parity/final>) [Parity runner](<C:/Users/xeuse/AppData/Local/Temp/NexusBeliefs-AI13-replay/parity.ps1>)

## Workload boundaries

The capture machine runs Windows x64 build 26300 on an AMD Ryzen 9 9950X3D with 32 logical processors and about 62 GiB system memory. The portable comparison uses MSVC 18 x64 Release. The native comparison uses UE 5.7 Development Editor with NullRHI.

Each workload times 120 scripted updates at a 100 ms simulation cadence. The number of listeners, track capacities, and input density are fixture settings. The five single-tier synthetic cases use 64 near listeners. The mixed case uses 100 near listeners with particles and 500 far listeners using Gaussian beliefs. Time is summed over all listeners in a frame. The portable allocation probe checks C++ allocations and RuntimeSupport attempts after preparation. Mode reduction and normalization are bounded by prepared particle and mode capacities. The particle work counter covers admitted particle prediction and likelihood operations.

The native fixture builds its transient world, collision floor, Recast mesh and loaded Foliage snapshot before timed updates. The frame sample includes shared Recast acquisition, near solid and exact Foliage probes, host adaptation, and core updates for all 600 listeners. The fixture feeds scripted sanitized detections through the host and shares one copied nav snapshot. It uses a loaded Foliage tile with no plants. Native physical probes are measured separately from the entire frame. The native allocation counter covers RuntimeSupport attempts. Portable C++ allocation probing runs in the standalone executable.

Manual phase timings measure exclusive association ranking, Gaussian application and track creation, particle prediction, negative coverage including reappearance, and mode reduction. Particle admission is included in whole update. Whole-frame measurements also include candidate copies, aging, publication, and instrumentation. The plan's 2 µs per-track and 1 µs per-percept figures remain unevaluated in these workloads. The fixtures count candidate visits and phase work across a changing population, so the costs here characterize the supplied frames.

## Synthetic results

Whole-frame medians of each statistic across three traced-off MSVC Release runs. Timings are in microseconds. The five 64-listener cases use the near tier. Association visits, particle work, coverage checks and nav queries are totals over 120 frames.

| Workload | Mean | P95 | P99 | Max | Prepared bytes | Association visits | Particle work | Coverage checks | Nav queries | Fallbacks |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| Steady | 40.849 | 42.400 | 57.300 | 84.500 | 9,677,824 | 7,616 | 0 | 0 | 0 | 0 |
| Delayed and reordered | 58.529 | 72.500 | 79.300 | 79.700 | 9,677,824 | 30,528 | 0 | 0 | 0 | 0 |
| Anonymous dense | 700.888 | 803.600 | 865.500 | 911.500 | 9,677,824 | 1,957,376 | 1,865,072 | 0 | 218,624 | 92,160 |
| Pool saturation | 203.828 | 210.600 | 231.300 | 234.000 | 8,052,736 | 245,120 | 245,275 | 0 | 122,875 | 23,041 |
| Missing tiles | 34.548 | 43.400 | 49.100 | 57.200 | 9,677,824 | 1,856 | 3,772 | 0 | 3,772 | 1,920 |
| 100 near / 500 far | 288.106 | 391.100 | 430.800 | 544.400 | 29,609,600 | 17,400 | 154,704 | 144,000 | 85,610 | 0 |

All six workloads reported zero C++ allocations and zero RuntimeSupport allocation attempts after preparation. In the mixed case the means were 8.123 µs association, 6.240 µs Gaussian, 24.155 µs prediction, 30.071 µs coverage and 38.668 µs mode reduction. The synthetic workload calls the portable runtime directly. [Run 1](<C:/Users/xeuse/AppData/Local/Temp/NexusBeliefs-AI13-replay/verification/final-fix/synthetic-1.csv>) [Run 2](<C:/Users/xeuse/AppData/Local/Temp/NexusBeliefs-AI13-replay/verification/final-fix/synthetic-2.csv>) [Run 3](<C:/Users/xeuse/AppData/Local/Temp/NexusBeliefs-AI13-replay/verification/final-fix/synthetic-3.csv>)

## Live results and Insights

The matched trace pair ran the same instrumented executable for 120 frames at 100 near and 500 far listeners. Both measured 22,824,000 prepared bytes, 17,400 association visits, 85,604 nav queries, 144,000 coverage checks, 9,000 qualified physical coverage probes, and zero RuntimeSupport allocation attempts. Manual timings below are per-frame sums in microseconds. Each table cell gives mean, P95, P99 and maximum in that order.

| Phase | Trace off | CPU, frame, bookmark and counters trace |
| --- | --- | --- |
| Whole frame | 554.822 / 753.500 / 1,011.000 / 1,105.000 | 587.176 / 834.300 / 985.400 / 987.600 |
| Recast acquire | 6.556 / 8.500 / 10.300 / 15.400 | 7.033 / 9.000 / 10.100 / 10.400 |
| Solid and Foliage probe | 36.823 / 66.000 / 122.600 / 126.600 | 40.775 / 69.100 / 77.700 / 115.000 |
| Host outside core | 95.471 / 139.500 / 202.800 / 224.000 | 104.806 / 173.500 / 203.600 / 204.000 |
| Association | 7.963 / 34.200 / 42.200 / 47.600 | 9.498 / 46.000 / 54.900 / 55.000 |
| Gaussian | 6.588 / 27.500 / 37.400 / 38.100 | 7.658 / 36.900 / 39.000 / 41.100 |
| Prediction | 30.103 / 73.700 / 102.700 / 121.300 | 34.315 / 106.500 / 114.700 / 117.600 |
| Coverage | 32.381 / 33.500 / 188.100 / 274.300 | 29.075 / 34.100 / 36.800 / 59.300 |

One-time world setup was 4,427.800 µs trace off and 4,440.100 µs trace on. One-time Recast extraction was 114.800 and 82.700 µs. The separate automation build with detailed scopes compiled out measured 442.058 / 631.400 / 822.500 / 1,112.500 µs whole frame. The matched pair contains one run per trace setting, which limits conclusions about overhead. [Trace-off log](<C:/Users/xeuse/AppData/Local/Temp/NexusBeliefs-AI13-replay/verification/trace-pair/Automation.log>) [Trace-on log](<C:/Users/xeuse/AppData/Local/Temp/NexusBeliefs-AI13-replay/verification/trace-pair/Trace.log>)

Unreal Insights exported CPU scopes with durations per invocation. Host update recorded 72,000 events at a 0.835 µs mean, core update 72,000 at 0.743 µs, association ranking 18,000 at 0.103 µs, Gaussian update 17,400 at 0.090 µs, and native acquisition 121 at 6.975 µs including the setup acquisition. The native extraction scope recorded one 79.100 µs event. The scope export also contains particle admission, prediction, mode reduction, reappearance and coverage. [Raw trace](<C:/Users/xeuse/AppData/Local/Temp/NexusBeliefs-AI13-replay/verification/trace-pair/beliefs.utrace>) [Timer summary](<C:/Users/xeuse/AppData/Local/Temp/NexusBeliefs-AI13-replay/verification/trace-pair/beliefs-timing-summary.csv>) [Timing events](<C:/Users/xeuse/AppData/Local/Temp/NexusBeliefs-AI13-replay/verification/trace-pair/beliefs-timing.csv>)

## Current limitations

- The Recast adapter copies a bounded, single-layer sampled graph. Physical projection, segment completeness and reachability are checked against native Recast. Graph sampling can omit narrow portals and stacked navigation.
- Coverage is a bounded explicit search sample backed by the pinned nav revision, solid visibility, and exact Foliage transmission. Broader searched areas need enough qualified samples. Missing coverage remains unknown.
- The host is caller-driven, game-thread owned, and bound to one opaque listener with increasing generations. The public integration seams allow independently owned nav and coverage providers. Project-specific scheduling and indoor portal-localized Hearing need producers to supply those inputs.
- The native fixtures use transient controlled scenes. They cover physics, actual Recast extraction and acquisition, retained leases across native rebuild, exact Foliage queries and the host update path. The standalone fixtures supply synthetic missing tiles and coverage rows. Direct World Partition chunk unload was checked by source inspection. Production maps and hardware need their own workloads.
