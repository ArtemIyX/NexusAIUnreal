# NexusAI runtime migration guide

Implementation snapshot: 2026-12-13. Checkpoints01-28 implementation and verification source are committed; checkpoint29 publishes this guide. Verification follows the user's implementation-first direction: Editor compilation and focused static checks. Standalone execution, stress/Insights and release gates are deferred. Delivered source fixtures do not establish an execution pass.

## Replace world-owned simulation with owned portable services

| Previous integration shape | Current replacement | Boundary |
| --- | --- | --- |
| Removed `UNexusUtilityWorldSubsystem`, its world tick and weak component agent storage | [FUtilityClientSession](../Source/NexusAIRuntime/Public/AIRuntime/UtilityClientSession.h#L13), immutable profiles and runtime stage1 | Client queues copied facts/targets and reads mirrors; Pump performs bounded I/O, not simulation advancement. |
| Removed `UNexusSpatialWorldSubsystem`, its tick and implicit provider discovery | [FSpatialClientSession](../Source/NexusAIRuntime/Public/AIRuntime/SpatialClientSession.h#L13), explicit sources/exposures/providers and stage2 | Clients submit generation-checked requests and acquire owned artifacts; optional Unreal provider bridge handles native engine work. |
| World-owned perception/knowledge evaluation | [FRuntimeConfig](../Source/NexusAIRuntime/Public/AIRuntime/RuntimeConfig.h#L37) enables independent builtins3–8 | Stimulus, Hearing, Vision, Attention, Beliefs, Blackboard consume portable values and immutable catalogs. Engine extraction remains outside execution. |
| HFSM callbacks, mutable borrowed planner definitions or automatic game actions | [Actions values](../Source/NexusAIRuntime/Public/AIRuntime/RuntimeActions.h), [Planning values](../Source/NexusAIRuntime/Public/AIRuntime/RuntimePlanning.h#L57), immutable factory programs | Stage9 owns HFSM/Reservations; stage10 returns bounded GOAP/HTN plans. External clients interpret intentions/plans and apply engine actions. No hot HFSM compilation or automatic plan executor. |
| Sequential subset replay installation | [BeginRuntimeRecording / ReadRuntimeReplaySetup / PrepareRuntimeReplay](../Source/NexusAIRuntime/Public/AIRuntime/RuntimeInstance.h#L94) | One complete transactional candidate covers Utility, Spatial and Perception/Blackboard/Actions/Planning. Existing subset methods retain their documented subset contracts. |

The optional [UNexusAIWorldSubsystem](../Source/NexusAI/Public/Runtime/NexusAIWorldSubsystem.h#L11) is a non-ticking lifecycle owner of pure host/client handles. It does not own mutable simulation state. [FUnrealRuntimeBootstrap](../Source/NexusAI/Public/Runtime/UnrealRuntimeBootstrap.h#L56) cold prepares the runtime, transport and client/bridge handles. Portable applications need neither subsystem nor World.

## Ownership, lifecycle and rate

1. Cold prepare immutable data, configured capacities, stages and endpoint roles. [FRuntimeInstance::Measure/Prepare](../Source/NexusAIRuntime/Public/AIRuntime/RuntimeInstance.h#L34) are fallible. Failed candidate preparation preserves the active instance/output under each API's contract. A successful Prepare invalidates old handles; retain and compare complete source/subject/incarnation keys rather than IDs alone.
2. Start obtains the single execution owner. Manual tools use the owner with Advance or StepTicks. Automatic execution uses [FRuntimeWorker](../Source/NexusAIRuntime/Public/AIRuntime/RuntimeWorker.h#L20) or [FUnrealRuntimeHost](../Source/NexusAI/Public/Runtime/UnrealRuntimeHost.h#L14). Transfer requires paused manual ownership, except the documented stopped Stop0 case; relinquish raw control aliases after success. [FRuntimeExecutionSession](../Source/NexusAIRuntime/Public/AIRuntime/RuntimeExecutionSession.h#L21) also supports explicit owner tools and stopped host readout.
3. Default rate is 70/1 Hz, with eight catch-up steps. These are configurable rational-rate settings, not frame-rate promises. Custom stage PeriodTicks and domain admission/evaluation budgets further limit work. [Clock results](../Source/NexusAIRuntime/Public/AIRuntime/RuntimeClock.h#L21) expose executed steps, carry, discarded elapsed time and overload/failure details. Wake/Notify requests do not create an early simulation tick. Automatic host time continues when an external client or game thread stops pumping.
4. Runtime state has one writer. External roles exchange copied request/reply values or immutable leases. Borrowed stage/input views are call-scoped. Retain the immutable snapshot/catalog revision for the lifetime of asynchronous work; final release must remain portable and independent of UObject/game-thread destruction.
5. RequestStop, then Join on a non-worker management thread. Stop cancels or safely detaches owned work locally; it does not wait for external clients/providers to acknowledge. Stop+Join retains exclusive host history for readout. Reset releases that claim. Quiesce controller/session callers before destruction or replacement. Stop-owned transport is permanently closed; restarting that transport-backed configuration requires fresh Prepare and roles. Join/platform failure retains ownership for explicit retry; destruction is not permission to free live worker storage.

## Status and teardown map

| Surface | Meaning/action |
| --- | --- |
| ERuntimeStatus::Ready | Operation accepted; advancement can still report stage/scheduler/admission failures in FRuntimeAdvanceResult, including FirstFailure and stop diagnostics. Check both layers. |
| Busy / OwnerConflict / StaleOwner / InvalidTransition | Serialize or retry contention as appropriate; verify current owner/lifecycle. Do not retain or reuse a transferred/stale raw token. |
| CapacityExceeded / AllocationFailure | Respect configured bounds and preserve prior active state/output as documented. Retry/reconfigure cold; do not silently truncate or allocate on the step path. |
| Transport Full / Empty / Closed and request terminal outcomes | These are transport/admission results, separate from domain dispositions. Keep correlation/generation keys; drain/retire using the role contract. Closed alone does not establish caller quiescence. |
| Planning Pending / BudgetExceeded / FactsUnavailable / Invalidated | Plan may complete later; a whole-attempt budget failure is terminal. Validity is explicit; missing data is not coerced to false. Selected facts or stale bindings invalidate copied plans. |
| Action Begin/Cancel intentions | ReadAfter is nonconsuming; explicitly ReleaseThrough acknowledged entries. Keep full invocation identities. Runtime Stop needs no external ACK and preserves the remaining stopped journal. |

Project teardown should stop external producers/bridge activity, close or retire client roles without waiting for game work, request runtime Stop, join its actual host, export any needed stopped history, then release/reset clients, host and bootstrap after callers are quiescent. Owned immutable artifacts may outlive their originating catalog/session. The runtime's internal teardown releases dependent Planning/Actions/Blackboard and other services before the catalogs/layout anchors they borrow; do not reproduce that private teardown by manually swapping child objects.

## Extension contract supplied by integrating projects

A custom [IRuntimeStage](../Source/NexusAIRuntime/Public/AIRuntime/RuntimeStage.h#L37) is explicit executable user code. The builtins' no-arbitrary-callback guarantee does not make an arbitrary supplied stage safe. Prepare its owned portable storage cold, report RetainedBytes honestly, register a nonzero unique ID and nonzero cost/period, and keep the stage object exclusively owned by one instance; OwnerKey may be zero. Avoid collisions with enabled builtin IDs1–10. Declare [SameTick or PriorTickFeedback edges](../Source/NexusAIRuntime/Public/AIRuntime/RuntimeStage.h#L75); Read only declared dependencies and publish copied bytes. Execute must be bounded and allocation-free and must not reach World/UObjects, block on external work or retain execution views. ResetForInstance cannot fail. StopForInstance must leave work cancelled or safely detached using owned portable storage, without allocation, external callbacks or client acknowledgements.

[Provider descriptors and ledgers](../Source/NexusAIRuntime/Public/AIRuntime/RuntimeProviders.h#L23) declare capabilities, metres, request/result schemas, exact peer identity, bounded in-flight credits, expiry and immutable context. Attach cold using fresh unissued roles and keep lane controllers alive for the documented lifetime. Return exact ticket/incarnation/revision keys over ordinary endpoints; support cancellation, stale/late completion and disconnected peers. A provider can be absent, delayed or silent without becoming a simulation clock or shutdown dependency.

A compliant production Vision ray backend is **not supplied** by this migration. Integrators supply an external solid-ray backend and, where selected, independent media/transmittance support; prepared local Foliage media is optional. [Vision modes/protocols](../Source/NexusAIRuntime/Public/AIRuntime/RuntimeVision.h#L26) support solid-only and explicit backend choices. Spatial visibility rays are not a substitute for the Vision contract. Native world/Recast/physics availability is project/environment dependent. Assets, transforms, native geometry and actor side effects must be extracted/applied by external clients on the threads required by the Engine; send only copied values or pure immutable cooked snapshots to execution. No integrating project's UObject/delegate/custom allocator/final-release callback is implicitly audited by the portable builtin guarantee.

## Complete replay and consumer entry points

[FRuntimeReplaySetup and InputsView](../Source/NexusAIRuntime/Public/AIRuntime/RuntimeReplay.h#L9) separate owned config/seeds/topology from call-borrowed input spans. Keep a complete bounded Start-to-first-Stop archive: admission requests/replies/snapshots/controls, every manifest and visibility prefix, provider topology/dispatches, all initial seeds and typed Spatial exposure StorageOrdinal aliases. Never-visible revisions remain in the manifest. Do not deduplicate physically distinct rasters by equal content. One final Stop is required; Stop0 is legal. Candidate preparation copies/owns inputs before publication; failure preserves the previous runtime. Read through the supported stopped session/worker/host surface after Stop/Join, rather than assuming every raw manual accessor accepts stopped ownership.

The [ordinary portable example](../Examples/Portable/README.md#L3) demonstrates sound→Beliefs→Utility→action and delayed Spatial result→committed fact→GOAP/HTN→action. Its client Pump does not step time. The shared archive compares canonical values/publication bytes, not object representations. [Minimal consumer](../Examples/Minimal/README.md#L7) links Nexus::AIRuntime via CMake/NexusAIRuntime.cmake and nexus_add_airuntime(). Checkpoint27 committed these files; the Editor build passed exit0/errors0 (4 actions, 9.12s), and focused independent static reviews were clear. Their documented standalone commands are delivered unexecuted; reading/build recipes is not proof of portable linkage or behavioral parity.

## Phase/checkpoint commit map

Source: [migration handoff](../Docs/NexusAIRuntime-Handoff.md#L3), implementation plan phase headings and read-only Git metadata. Short SHAs below identify scoped historical commits. Plan checkboxes are not the current evidence ledger.

| Phase | Checkpoint → commit | Scope |
| --- | --- | --- |
| 0 | 01→e640ad2; 02→7f7bfd1 | Behavior characterization, inventory/harness |
| 1 | 03→f51537a; 04→537b183; 05→596b02a | Lifecycle, fixed-step clock, bounded scheduler |
| 2 | 06→539924b; 07→6c971e8; 08→13c1caa; 09→9015b1f | Channels, endpoints, snapshots, request admission/replay |
| 3 | 10→92636c4; 11→4a6f4cc; 12→529d79a | Native worker, independent shutdown, Unreal host |
| 4 | 13→3e2396b; 14→a2b1aa2; 15→b784b1b | Utility state, revisions/endpoints, consumer migration |
| 5 | 16→e6c6559; 17→9b1e967; 18→e8b798f; 19→0ebbe6d | Provider contracts, Spatial work/queries, consumer migration |
| 6 | 20→3ff1efc; 21→13852f2; 22→00cc2a7 | Stimulus/Hearing, Foliage/Vision, Attention/Beliefs |
| 7 | 23→baa1137; 24→b625c9d; 25→5686881; 26→b474dca | Blackboard/ConditionVM, HFSM/Reservations, GOAP/HTN, complete replay/client pipelines |
| 8 | 27:09f6bab; 28:8532457 (source; execution deferred); 29 this document | Execution closure/portable consumer, stress evidence, migration guide |

Additional prerequisite commit `2bcc4ac81046111295e906e2195cd75c26830c86` precedes24 and adds fallible HFSM preparation/trusted guard access; it is not a separately numbered checkpoint.

## Evidence boundaries and deferred work

- Historical checkpoint24 executed AIRuntime Debug315/315 and Release315/315, plus isolated Unreal NexusAI229/229 and targeted Actions.GameThreadStallReplay1/1; Editor and Game builds also passed at that checkpoint. These are historical snapshot results, not current25–27 behavioral evidence. The concrete saved AssetClassConstraints assertion regression passed historically; the user's original unspecified assertion popup was never positively identified.
- Checkpoints25 and26 have actual Root Editor compilation and focused independent static review evidence. Their new planning/complete replay/client source fixtures were not executed under the user's implementation-first refinement. Do not claim current semantic replay, game-thread-stall progression, zero hot allocations or standalone execution from those source fixtures. The checkpoint25/26 final-evidence attachments and final handoff give exact build scope and limits.
- Checkpoint27 reusable helper/consumer and engine cleanup passed independent static reviews; owned-path/provider/public-domain closure audits found no material remaining engine dependency. Actual UE5.7 Editor Win64 Development compilation passed exit0/errors0,4actions9.12s. Standalone CMake configure/link/run and all runtime execution remain deferred.
- Checkpoint28 execution, standalone configure/build/execution, full automation/fault sweeps, Linux/weak-memory/sanitizer runs, stress, Insights/performance, Game/Release/Shipping/package gates and broad release verification remain **DEFERRED** unless the user separately authorizes them. Native WITH_RECAST=0 matching-engine evidence was also not established by portable Recast-free tests. This guide does not mark deferred acceptance or release gates passed.

## Checkpoint 28 source delivery

[RuntimeCompleteStressTest.cpp](../Tests/Standalone/AIRuntime/RuntimeCompleteStressTest.cpp) supplies bounded instances/faults/hot cases. The instances case repeats two concurrent all-enabled instances three times with asymmetric combined Pump cadence and no-client intervals, checking all ten stage observations and request conservation. Fault source enumerates measured normal Prepare/complete-replay allocation positions, allows legitimate optional fallback success, and checks prior state/output preservation on failure plus final all-stage outputs on successful replay. The warmed hot window calibrates ordinary/aligned allocation recording and RuntimeSupport denial on the manual owner thread across Step/Pump/Stop; setup and archive capture are excluded.

The [CMake registrations](../Tests/Standalone/AIRuntime/CMakeLists.txt) use runtime-stress-composition for these cases and append runtime-stress-components to eleven existing pressure, reconnect, retained-history, cancellation and silent-provider cases. The full scenario varies one combined client/provider/read Pump; those component cases are separately labeled, not concurrent full-pipeline pressure proof. Fault positions cover the observed normal recipe, not every possible topology or failure branch. Native-worker-thread hot instrumentation remains a future enhancement.

Independent static review was clear against the frozen source. This source is uncompiled and unexecuted. Stress, rollback, zero-allocation, race/leak and performance results remain deferred; no new pass or measurement is claimed.

## Integration examples

- Portable minimal: [main.cpp](../Examples/Minimal/main.cpp) and [CMake recipe](../Examples/Minimal/CMakeLists.txt). Include the public helper, call nexus_add_airuntime(), and link Nexus::AIRuntime. The example cold-prepares all builtin stages, starts the native worker and stops/joins; it promises no completed tick.
- Portable causal client: [NexusRuntimeClient.cpp](../Examples/Portable/NexusRuntimeClient.cpp) and [README](../Examples/Portable/README.md). Pump moves copied endpoint data; the worker advances independently. Read every failure/status and preserve configured capacities.
- Unreal automatic host: [complete pipeline source fixture](../Source/NexusAITests/Private/Runtime/UnrealRuntimeCompletePipelineTest.cpp) shows the same public scenario moved to FUnrealRuntimeHost with AutomaticWorker, stopped readout and replay. This checkpoint26 fixture is authored, unexecuted. [Bootstrap](../Source/NexusAI/Public/Runtime/UnrealRuntimeBootstrap.h) offers cold Measure/Prepare, client/bridge handles and StartHost; [lifecycle owner](../Source/NexusAI/Private/Runtime/NexusAIWorldSubsystem.cpp) demonstrates optional project ownership. Native provider bridge preparation and pumping stay outside AI execution.
- Manual/replay: [complete pipeline source fixture](../Tests/Standalone/AIRuntime/RuntimeCompletePipelineTest.cpp) and [public archive/scenario](../Examples/Portable/NexusRuntimeClient.h) demonstrate manual and native-worker comparison. This checkpoint26 fixture is authored, unexecuted.

Example and verification commands describe later user-run work. No commands in this guide schedule or authorize an automatic full-suite, standalone, Insights or release run.

## Current acceptance checklist

- [x] Portable runtime, transport, execution hosts and independent stage implementations delivered through checkpoint27.
- [x] Utility and Spatial world-driven simulation owners removed; optional Unreal clients remain outside execution.
- [x] Complete recording/replay APIs and composed client scenarios delivered as source.
- [x] Reusable portable CMake entry and all-stage minimal consumer delivered as source.
- [x] Editor compilation and focused independent static reviews for checkpoints25-27 passed.
- [x] Checkpoint28 bounded stress/fault/hot fixture source delivered and independently statically reviewed; compilation/execution deferred.
- [x] Migration, lifecycle, rates, statuses, ownership, examples, commit map and evidence limits documented.
- [ ] Current standalone consumer configure/link/run and complete replay fixtures: deferred.
- [ ] Current targeted Unreal automation and user Editor/PIE behavior checks: user-run/deferred.
- [ ] Checkpoint28 stress, fault coverage, complete-path allocation counts, sanitizer/race/leak evidence: deferred.
- [ ] Insights, achieved-rate/jitter/deadline/queue/snapshot-age/shutdown measurements: deferred; no new performance numbers or thresholds claimed.
- [ ] Linux/weak-memory execution and matching native WITH_RECAST=0 Engine variant: unverified.
- [ ] Game/Release/Shipping/package and broad release-candidate gates: deferred.

Historical checkpoint results remain tied to their own commits. The original unspecified assertion popup was not identified; future diagnosis needs its exact message/stack. This implementation pass does not claim that popup was fixed.

## Rollback

Each numbered checkpoint has a scoped commit. Revert dependent commits in reverse order, including paired consumer/asset changes, using the project's normal reviewed Git workflow. Keep one simulation owner per instance. Do not restore a legacy world tick alongside a portable worker or retain stale endpoint/subject/revision identities across replacement. The handoff preserves prior checkpoint contracts and historical evidence.