# NexusAI runtime migration handoff

## Baseline and active checkpoint

- Objective: all 29 checkpoints in `NexusAIRuntime-Implementation-Plan.md`.
- Initial HEAD: `2cfa3f4ca0475f3d61d897bb79e04c8e031f35ff`, branch `AI-16`. Plan baseline `85a7154d`; intervening commit removes AGENTS.md. Do not restore it.
- Initial status: only untracked `Docs/` (implementation plan and orchestrator prompt). No staged changes. Preserve these source documents.
- **01 committed**: `e640ad230acd985435b9d96dce2ccaa80f031661` — Runtime: Characterize Utility and Spatial host behavior. Exact reviewed blobs: Spatial f2239a10f2c42852fb4b84140997eaf849106571; Utility f39088b192c62941c48227e23fc8da74aa631ff2. Commit changed only those two cpp files. Revised editor build passed; isolated affected automation discovered **15 tests, all passed**, exit0. Baseline before additions discovered12, all passed. Review found native-provider full-suite failure; explicit SKIPPED branch fixed it, fresh independent review found no blockers. Reviewer reports under `.agent/reviews/checkpoint01*` (untracked evidence).
- **02 committed**: `7f7bfd150b66128282963226469ad22c136d7761` — Runtime: Add standalone migration harness and dependency inventory. Debug/Release CTest4/4 passed. Initial review found cross-provider fake ticket collisions; fixed with lifetime-scoped identity/nonmovable providers and bilateral foreign Poll/Cancel regression. Fresh re-review: no blocking findings. Fake tickets cannot outlive provider fixtures; this does not establish production cross-lifetime or concurrency safety. Commit includes only harness3 files and this inventory.
- **03 committed**: `f51537afa7bbab8ae7d4c20eec6bdea0fcf8f296` — Runtime: Add independent instance lifecycle and bounded preparation. Debug/Release CTest9/9 passed each; all3 allocation failures preserve prior state; eight barrier-synchronized Start contenders grant exactlyone owner. Editor build passed (168actions21.76s), NexusAI.Runtime automation discovered1/passed1, no skips. Independent review found no actionable defects. Residual: deterministic contention tests cover Start only; global identity/epoch exhaustion is statically guarded rather than traversing2^64 operations. Commit changed14 scopedfiles; original plan/prompt remain untracked.
- **Phase 0 complete**. Active integration checkpoint: **04**, fixed-step timing. Candidate complete/writers stopped; Debug/Release CTest15/15 passed each, including6 clock groups. Tests cover boundary snap/nextafter, default70Hz, partitions/carry/catchup, huge finite input/counter overflow/tickmax transactionality, pause/resume, wrongowner, independent instances and external-thread zero RuntimeSupport attempts. Candidate editor build/review next. Worker owned AIRuntime clock/config/integration and clock tests; root owns docs. **05–29 pending**. Do not report migration complete until release gates pass.

## Environment and baseline evidence

- Host: AMD Ryzen 9 9950X3D, 16 physical / 32 logical cores, Windows, PowerShell 5.1.
- CMake 4.4.0-rc2; Visual Studio 18 Community; standalone MSVC 19.51.36263.0, toolset 14.51.36231, Windows SDK 10.0.26100.0.
- Project: `C:/Users/xeuse/repos/NexusAIExample/NexusAIExample.uproject`, EngineAssociation 5.7. Existing receipts identify 5.7.4 CL51494982. Targets: NexusAIExampleEditor (Editor) and NexusAIExample (Game), Win64.
- CMake sources: `Tests/Standalone/{Utility,Spatial,StimulusBus}`. Builds: `%TEMP%/NexusAI-Verification/<Suite>`. Configured with BUILD_TESTING=ON, built Debug and Release, CTest with --output-on-failure --no-tests=error.
- Baseline logs `%TEMP%/NexusAI-Baseline-{Utility,Spatial,StimulusBus}.log`: Debug and Release **Utility 4/4, Spatial 8/8, StimulusBus 6/6 passed**. No portable baseline failure observed.
- Unreal registry is stale. Actual installation: `C:/Users/xeuse/Epic Games/UE_5.7`. Baseline NexusAIExampleEditor Win64 Development build passed (562 actions, 44.50 seconds; `%TEMP%/NexusAI-Editor-Baseline.log`). Isolated affected automation discovered15 and passed15 after checkpoint01. Flags: -ExecCmds="Automation RunTests NexusAI.Utility.Runtime+NexusAI.Spatial.WorldHost" -TestExit="Automation Test Queue Empty" -DisablePlugins=NexusNavQueryUnreal,NexusPhysicsQueryUnreal -unattended -nullrhi -stdout -FullStdOutLogOutput -abslog=<path>.
- Native companions default disabled. Initial native filters without enable flags skipped coverage; explicitly enabling runtime without building failed module loading. Correct UBT build flag from TargetRules.cs: `-EnablePlugin=NexusNavQueryUnreal+NexusPhysicsQueryUnreal` (singular). Native-enabled editor build then passed. Runtime flag is `-EnablePlugins=NexusNavQueryUnreal,NexusPhysicsQueryUnreal`. Native Spatial filter plus baseline discovered11: **10 native tests passed; fake baseline explicitly SKIPPED**. Exit0, `%TEMP%/NexusAI-Automation-Native.log`. Warnings: nonpreferred VS2026 compiler, EditorPerf menu, missing RecastNavMesh in temporary fixture worlds. No dependencies upgraded.
- context-mode command executed baseline but response failed because DB schema v9 differs from server expected v6. Results recovered using Search on logs. Doctor confirms stale plugin/schema; do not upgrade unrelated dependencies. Use normal commands with bounded log output as fallback.

## Migration dependency evidence (initial inventory; expand in 02)

| Execution edge | Current owner / evidence | Destination |
|---|---|---|
| Utility time | NexusUtilityWorldSubsystem.cpp:40; 70 Hz, cap eight | 04 portable clock |
| Utility scheduling / weak component lookups | NexusUtilityWorldTick.cpp:29–90 | 05 scheduler; 13 state |
| Utility preparation / mutation / stop | NexusUtilityAgentComponent.cpp:12–54 | 13 portable slots; 14 client publication; 15 cutover |
| Hidden asset access during wake and evaluation | NexusUtilityAgentComponent.cpp:107–122; NexusUtilityAgentDecision.cpp:66–88 | 14 cooked immutable revisions |
| Spatial tick orchestration | NexusSpatialWorldTick.cpp:52–94; pump → jobs → queries → admission | 16 providers; 17 tiles; 18 queries |
| Spatial discovery / owner capture | NexusSpatialWorldSubsystem.cpp:19–21,57–116 | optional client; 19 preview sessions |
| Spatial query budgets | NexusSpatialWorldQueryLifecycle.cpp:65–66, {4,2,64} per tick | 18 explicit per-step units |
| Beliefs host / coverage world reads | NexusBeliefsHost.cpp:21,56,61,67; NexusBeliefCoverage.cpp:30–32 | 22 portable stages + optional extraction |
| Foliage preparation / publication | FoliageWorldAdapter.cpp:11,84 | 21 immutable client publications |
| HFSM synchronous host callbacks | HfsmTask.h:9–15; HfsmRuntimePath.cpp:51,69; HfsmRuntimeTick.cpp:83 | 24 owned simulation callbacks emitting values |
| Beliefs borrowed navigation | BeliefUpdate.h:18; BeliefRecastStorage.h:30–31; RecastBeliefNavigation.cpp:28,60 | 22 retained portable revision, external Recast extraction |
| Vision borrowed provider refs | VisionTransmittancePort.cpp:41–56; VisionTransmittanceChildren.cpp:24–54 | 21 owned provider lifetime, drain replacement, independent solid-only mode |
| Editor preview weak host | SpatialEditorPreviewSession.cpp:22–72,98–106; NexusSpatialQueryPreview.cpp:37–100,145–171 | 19 isolated sessions |
| Utility editor capture | UtilityEditorSession.cpp:23–55; UtilityAssetToolkitLive.cpp:23–31; UtilityAssetToolkit.h:86–88 | 15 external capture client |
| Private Insights headers | feature build-selected engine macros | 27 audit both builds |
| Production navigation provider | sibling NexusNavQueryUnreal: factory Create, AcquireTile, Project, reachability game-thread bound | 16 optional snapshot/request client |
| Production physics provider | sibling NexusPhysicsQueryUnreal: Submit/Poll/Cancel/BeginShutdown/Pump game-thread bound | 16 optional async client, thread-safe final release |

Sibling provider plugins are outside this Git root. Fake providers demonstrate portable behavior only. Never pass native world-backed providers directly to the worker. Include callbacks, cancellation, destruction and last-reference release in audits.

## Characterization contracts

Utility scheduler cadence uses `(OwnerId ^ Salt) % Period == Tick % Period`, where Salt is SliceId times 0x9E3779B97F4A7C15ULL with unsigned wrap (SchedulerCadence.cpp:27). Wake and retained eligibility bypass cadence. Near ID1 and far ID2 initially wake at tick1; near periodic4/14/24/34/44/54/64, far32. Preserve default near10/far70 tick periods. Investigator's initial zero-salt assumption was corrected against source before review.

Existing tests UtilityLiveDecisionTest, UtilityLiveTargetsTest, UtilityPendingTargetLivenessTest and SpatialWorldHostTest cover replacement/removal, rollback, cancellation and leases. Preserve them. WorldHost fake fixtures return success without exercising assertions when native factories are present; run with companion providers disabled and distinguish skipped coverage. Run native integration separately.

## Checkpoint 02 preparation

Build boundary inventory: NexusAI depends on Core/CoreUObject/Engine and feature modules; NexusAIEditor owns editor/Slate tools; NexusAITests is UncookedOnly. Portable feature Build.cs files retain Core only for Unreal registration/guarded diagnostics. RuntimeSupport exposes Core under NEXUS_RUNTIME_SUPPORT_UNREAL; standalone compile helper supplies its portable path. Attention/Beliefs/Foliage/Hearing/Spatial/StimulusBus/Vision publicly expose RuntimeSupport; ConditionVM exposes Blackboard; Vision privately depends on Foliage. GOAP/Reservations/ConditionVM privately consume RuntimeSupport. Scheduler/HFSM/HTN/Blackboard have private Core. Utility publicly consumes Core and RuntimeSupport. New AIRuntime/AITransport must explicitly declare every consumed feature and keep Core private unless public headers require it. No import of feature Private headers is authorized.

Read-only inventory complete. Public/private source scan of Attention, Beliefs, Blackboard, ConditionVM, Foliage, GOAP, Hearing, HFSM, HTN, Reservations, StimulusBus and Vision found no direct UObject/world/game-thread execution usage beyond guarded private Insights headers. This does not prove indirect provider/callback safety. Enclosing host Source has no direct subsystem/component consumers; serialized assets remain unaudited.

Harness planned under Tests/Standalone/AIRuntime: fixed canonical trace storage/comparison with mutation negative cases; checked fake integer time; bounded delayed/cancellable provider retaining copied revision/payload and generation tickets; RuntimeSupport deterministic allocation-failure checks. AllocationAttempts/countdown are thread-local and disabled Shipping; sample on actual owner thread. Existing Attention allocation probe throws on allocation failure, so do not import it into exceptions-disabled harness without separate treatment.

## Checkpoint 03 frozen implementation contract

Portable instance, no clocks/stage execution/transport yet. Config defaults: MaxAgents1024 (zero valid), MaxStages64 (nonzero), MaxReservedBytes64MiB. Measure state and actual agent/stage registration bookkeeping payload storage before allocations; exclude allocator metadata. Prepare candidate-then-swap, preserve active on failure, reject running reconfiguration. Start produces unique-instance/epoch owner, second owner rejected; epochs never reset. Identity allocator must prevent ABA after instance address reuse. Atomic operation gate covers mutations and TryObserve, returning Busy without modifying output. Stop idempotent and allocation-free; reset releases only while quiescent. Destructor requires host joined. No UObject, OS thread identity or callback ownership. Later04 clock,05 stage slots,13 agent slots populate these preallocated capacities.

## Checkpoint 04 frozen implementation contract

Pure owner-local RuntimeClock helper plus gated instance Advance/StepTicks/Pause/Resume. Authored rational RateNumerator70/RateDenominator1 (each1..1e6), catchup8 (1..1024). Tick uint64 plus bounded fractional phase, no wallclock. Prepare validates before allocation. Integer stepping exact and bounded by configured catchup limit, preserving fractional carry; excess count rejected. Elapsed invalidnegative/NaN/Inf rejected; zero succeeds. Compare remainingcap interval before scaling hugefinite input. Overload clamps total priorcarry+elapsed and drops fractional excess; checked total discardedseconds and overloadevents. Narrow documented8*DBL_EPSILON phase-boundary snap; canonical ticks compare exactly, carry uses boundedtolerance. Paused input returns successful0steps after validating inputs, preserves phase and discards; stop/start preserves clock, Prepare resets. Tick/counter overflow rejectswholecall without mutations/outputwrites. Pure helper initialtick supports replay/overflow tests; no runtime tick setter.

## Upcoming checkpoint risks

- **04**: old cap clamps prior carry plus elapsed before stepping; overload discards fractional excess too. Preserve this, validate huge finite elapsed before multiplication, reject tick overflow transactionally. Floating input partition equality can only promise identical admitted integer ticks and bounded carry tolerance; document numerical boundary handling. No wallclock in simulation.
- **05**: existing Scheduler uses std::vector copies/reserves in Initialize and std::make_unique plus vector scratch in first PlanTick. RuntimeSupport fault injection does not cover these. Fallible preparation and allocation-free maximum-capacity operation require changes through Scheduler public API; warmup alone does not prove recoverable allocation failure. No private-header imports.
- **05 dependencies**: same-tick DAG determines execution order of admitted stages; non-admitted predecessors leave last committed revision/age. Feedback edges bind tick-entry revision and are excluded from DAG. Scheduler admission alone cannot guarantee dependency closure; freeze freshness contract before implementation.

## Workflow and continuity

Read goal objective before assignments; use numbered checkpoints. One active integration checkpoint, disjoint ownership, no recursive delegation. Freeze tested candidate, independent read-only review, resolve findings, scoped staging and one commit per checkpoint. Never stage untracked original plan/prompt without deliberate ownership. Record exact tests, review, commit and remaining gates here after each checkpoint.
