# NexusBeliefs implementation plan

**Roadmap item 18.** Build portable entity tracks and Gaussian position estimates first. Then add nav-constrained particles, negative evidence, and read-only search hypotheses. Integrate with Unreal through narrow adapters and verify that beliefs change only when allowed evidence or time advances.

Planning baseline is the clean `AI-13` checkout at `238dd28`. Recheck branch, HEAD, index, and worktree before implementation.

## References

- [Roadmap order](Reference/20-roadmap/build-order.md#ordered-list-first-20-work-items)
- [Tracks and lifecycle](Reference/03-memory-beliefs/tracks.md) · [Data association](Reference/03-memory-beliefs/data-association.md) · [Truth leak guards](Reference/03-memory-beliefs/truth-leak-guards.md)
- [Navmesh particle design](Reference/03-memory-beliefs/navmesh-particle-filter.md) · [Accepted navmesh decision](Reference/00-overview/decisions/adr-0007-navmesh-particle-beliefs.md)
- [Vision detection stages](Reference/02-perception/vision-detection-stages.md) · [Sound localization](Reference/02-perception/sound-localization-error.md) · [Viewshed design](Reference/06-spatial-reasoning/influence-maps-and-viewsheds.md)

## Architecture and scope

| Path | Ownership |
|---|---|
| `Source/NexusBeliefs/Public/Beliefs/` | Portable runtime façade, evidence and configuration types, navigation and coverage contracts, read-only views. Put each public struct and enum in its own file. |
| `Source/NexusBeliefs/Private/Beliefs/` | Validation and workspace, track lifecycle, association, Gaussian estimates, particles, hypothesis reduction, and optional guarded profiling. |
| `Source/NexusBeliefs/NexusBeliefs.Build.cs` and `NexusAI.uplugin` | Register a `Runtime` module, use C++20 and the existing export convention, and declare only consumed dependencies. Reuse `NexusRuntimeSupport` for fallible storage and diagnostics. |
| `Source/NexusAI/Private/Perception/Beliefs/` | Host evidence conversion, scheduling, and adapter ownership. Keep live navigation and evidence-source integration here. |
| `Tests/Standalone/Beliefs/` and `Source/NexusAITests/Private/Beliefs/` | Engine-free fixtures, replay, and benchmarks, plus Unreal automation in the existing UncookedOnly test module. |

The portable module accepts bounded batches of sanitized percepts and immutable navigation or coverage input. It owns track handles and never exposes full-world entity handles or mutable storage to readers. Host adapters may use perception-time samples to construct authorized observations. Decision layers get read-only estimates, modes, and transitions. Episodic storage, learning, squad communication transport, and full tactical viewshed generation have separate implementations. This item defines the seams and provides a working nav and negative-evidence integration through the host.

Use explicit status returns, exceptions disabled, fallible preparation, and platform-selected invariant diagnostics. Keep validation outside assertions. Use metres for portable positions and microseconds for timestamps, with Unreal centimetres converted at the host boundary. Default to the reference's position mean and scalar uncertainty for the first Gaussian implementation. Add covariance or a more complex filter only if acceptance scenarios demonstrate a need.

## Phase 0 — Freeze evidence and ownership contracts

1. Read the upstream headers and trace producer, ownership, retention, and invalidation for Vision, Hearing, and Attention. Capture reference replays for upstream paths affected by integration.
2. Resolve the payload gap. [Vision observations](../Source/NexusVision/Public/Vision/Data/Structs/VisionObservation.h) carry stage, freshness, time, and opaque routing with no estimated position. [Hearing propagation](../Source/NexusHearing/Public/Hearing/Data/Structs/HearingPropagationResult.h) carries arrival and level with no localization wedge. [Attention cognition](../Source/NexusAttention/Public/Attention/Data/Structs/AttentionCognitive.h) carries the cue reference and release time. Specify where the sanitized payload is produced, who retains it through maturity, and how the adapter rejects expired or unmatched payloads. Obtain visual estimates from the sampled detection evidence and hearing wedges from a localization adapter. Preserve existing observation contracts where additive seams suffice.
3. Define source ID, sample time, delivery time, audience, provenance, uncertainty, and authorized recognition cues. Treat Glimpse and Noticed as weak estimates, and reserve strong visible reacquisition for fresh Identified or Recognized evidence. Only authorized recognition supplies an individual identity cue.
4. Define the clock and ordering. The host supplies monotonic update time. Define an accepted lateness window and stable tie keys. Start with forward-only filtering. Weight late evidence by sample age, reject inputs beyond the configured window, and prevent stale evidence from rewinding lifecycle timestamps. Define deduplication and its retention bound. Deterministic replay applies to the same admitted input and update sequence.
5. Freeze two contract examples. A delayed sound must produce an uncertain belief without revealing the true source. A sighting lost behind foliage must age naturally until new evidence or qualified coverage arrives.
6. Review the dependency graph and public DTOs. Check that the only navigation question available to the core concerns traversability of candidate positions.

**Gate:** every evidence field has an authorized source, a lifetime, and a failure policy. Freeze the fixture format and any minimal upstream changes before starting the core.

## Phase 1 — Portable runtime, preparation, and track pool

1. Register the module and create a standalone CMake target with exceptions disabled. Use private implementation headers and portable public includes.
2. Define track handles with a slot and generation, lifecycle states, evidence kinds, settings, status codes, and read-only summaries. Define the lifetime of returned views and how consumers copy data across update boundaries.
3. Implement bounded preparation for track records, pending evidence, scratch buffers, particles, and output transitions. Check count products and byte limits first. Build the candidate before publishing it. Define output overflow and slot eviction rules with stable tie-breaking. Reject stale generations.
4. Add instrumentation for candidate caps, drops, invalid inputs, stale references, capacity failures, high-water marks, and prepared bytes.

**Gate:** Debug and Release pass invalid-limit, allocation fault, unchanged-active-state, stale-handle, bounded-overflow, and zero-steady-state-allocation tests. Keep the module buildable before the first estimator lands.

## Phase 2 — Gaussian tracks, association, and lifecycle

1. Implement Gaussian state with a mean, scalar position uncertainty, and bounded velocity. Seed from authorized estimates, predict from elapsed sample time, grow uncertainty while unobserved, and constrain updates to finite configured ranges. Define confidence decay and minimum variance.
2. Implement association in this order: audience and evidence compatibility, travel gate, spatial likelihood, authorized identity scoring, and ambiguity handling. Use stable track keys to break ties. Create an anonymous track when evidence is ambiguous and capacity permits. Use bounded eviction when full. Keep recognized identity and mere descriptor separate.
3. Implement `Visible → Recent → Lost → Stale` with reacquisition from fresh visual evidence. Initially represent Lost with a wide Gaussian. Keep search exhaustion and its reason distinct from ordinary timeout. Define same-timestamp transition ordering.
4. Add conservative merge and split handling after core matching. Keep mutually incompatible simultaneous observations separate. Require recognized identity or bounded spatial, temporal, and source consistency before merging. Track provenance and deduplicate evidence across merge. Provide stable invalidation for retired handles.
5. Publish read-only queries for tracks, finite position estimate and uncertainty, confidence, lifecycle, source provenance, and transitions. Keep transient query arrays within prepared capacity.

**Gate:** replay stationary, moving, crossing, missing, aliased, delayed, recognized, and reacquired targets. Assert that an anonymous hearing cue cannot identify a target. Compare exact canonical replay bytes for repeated captured inputs on the same supported toolchain.

## Phase 3 — Perception adapters and host scheduling

1. Add the Unreal-owned bridge from fresh visual estimates and maturated auditory evidence into belief batches. Use bounded storage keyed by opaque observation or cue IDs. Group work by authorized audience and route at the agreed simulation phase.
2. Provide an engine-free localization fixture and a host localization path that uses estimated direction, range uncertainty, and confidence. Preserve a diffuse report or reject the location update when the required localization inputs are absent. Keep source position and identity out of the belief payload.
3. Bind the read-only consumer view and expose diagnostic counters. Preserve upstream provider replaceability. Verify cancellation, delayed cue expiration, duplicated progress messages, and lifetime on shutdown or world replacement.
4. Add an end-to-end fixture from valid visual evidence to a Visible track, into Recent and Lost as evidence ages, then back to Visible on a fresh qualified sighting.

**Gate:** scoped portable and Unreal tests pass. Prior perception replays remain byte-identical where the contracts are unchanged. Add a structural truth-isolation check and a behavioral test that changes hidden ground truth while holding admitted evidence constant.

## Phase 4 — Nav-constrained particle prediction and positive evidence

1. Define a replaceable, read-only navigation contract for projection, neighbours, bounded traversal, and revision identity. Supply a deterministic graph fixture first. Adapt an existing suitable Unreal navigation interface at the host boundary, including missing-tile status and revision changes.
2. Seed particles when a track becomes Lost. Allocate from a capped shared pool with stable importance ordering. Use a seed derived from reproducible inputs and stable per-track draw order. Fall back to the Gaussian estimate when the nav revision is missing or the pool is exhausted.
3. Predict at a configured cadence using constrained speed and bounded graph traversal. Start with velocity continuation and stay-put priors. Add extensible prior inputs where semantically supported. Freeze a stable neighbour order, compensate for bounded elapsed ticks, and leave cross-thread parallelism until single-thread replay passes.
4. Apply positive likelihoods from visual estimates, sound wedges, and sanitized report inputs. Normalize finite weights. Compute effective sample size and use deterministic systematic resampling at the frozen threshold. Enforce per-update particle and nav work limits.
5. Produce bounded weighted modes. Respect nav separation when grouping modes. Generate expected reappearance points only where the nav and coverage sources expose an eligible boundary and predicted path. Return an empty point set when coverage is unavailable.

**Gate:** tests prove graph reachability, deterministic seeds, reproducible updates, partition/revision fallback, stable pool admission, finite weights, and correct reacquisition. Disconnected nav regions must remain separate hypotheses when evidence supports both.

## Phase 5 — Negative evidence and exhausted search

1. Define explicit coverage samples or snapshots with source, audience, revision, sample time, observed strength, and an event or generation key. Implement synthetic coverage first. Build an Unreal host path from confirmed observations of searched regions. Keep larger squad viewshed generation behind the same contract.
2. Apply negative evidence once per eligible sample and only to hypotheses covered at the relevant time. Fade or reject stale coverage, saturate the strength to its agreed range, and resolve same-update positive evidence before exclusion where the two conflict.
3. Missing nav, unloaded tiles, absent coverage, deferred rays, occluded areas, and opaque foliage supply unknown coverage. An empty perception result alone supplies no exclusion.
4. Discount supported particles by the reference likelihood factor. Detect weight collapse before normalization, reinject from the last known distribution within a fixed budget, and report search exhaustion when the configured reinjection policy is spent. Release particle storage on reacquisition or retirement.
5. Add corridor, branch, opaque foliage, duplicate coverage, contradictory evidence, and fully searched fixtures. Verify the estimated reappearance outputs disappear when coverage or navigation cannot support them.

**Gate:** two-path fixture loses weight only on the confirmed searched path. Hidden and unstreamed regions retain their hypotheses. Repeated evidence cannot clear the same region twice. Exhaustion and reacquisition produce deterministic transitions and reclaim prepared capacity.

## Phase 6 — Unreal verification, replay, and benchmarks

1. Run portable Debug and Release builds and CTest first. Run Unreal Development Editor build and scoped `NexusAI.Beliefs`, `NexusAI.Vision`, `NexusAI.Hearing`, and `NexusAI.Attention` automation. Build Win64 Shipping and verify the exception-disabled compile configuration. Include Foliage automation where the coverage adapter integrates it.
2. Replay canonical evidence, settings, nav revisions, coverage, and random seeds. Serialize logical fields in a fixed order and omit padding and timings. Report same-toolchain byte equality separately from cross-toolchain numeric tolerances. Compare upstream baselines for changed integrations.
3. Benchmark steady, delayed/reordered, anonymous dense, pool saturation, missing tiles, and mixed-tier workloads. Include 100 near / 500 far for comparison with prior perception work. Record measured mean, P95/P99, maximum, work counts, prepared bytes, and allocations. Measure association, Gaussian update, particle prediction, coverage update, and host costs separately.
4. Add guarded Insights scopes around those phases. Collect comparable measurements with tracing disabled and enabled. Use the reference budgets as initial targets, including the track document's 2 µs per track and the association document's typical 1 µs per percept. Give every adopted threshold a workload and environment. Keep synthetic benchmarks separate from live navigation, visibility, or game-world measurements.
5. Use deterministic fail-at-allocation tests for preparation, replacement, and publication. Verify no partial output, no lost prior snapshot, and zero hot-path allocation under repeated updates.

**Gate:** verification report records commands, results, replay hashes, capacity statistics, traces, and limitations. The report states which host adapters were exercised with live engine data and which used fixtures.

## Checkpoints and handoff

| Checkpoint | Intended scope |
|---|---|
| Plan and contracts | Document baseline and evidence seams. |
| Portable core | Bounded module skeleton, preparation, and track handle tests. |
| Gaussian beliefs | Association, lifecycle, and replay coverage. |
| Host integration | Sanitized adapters, simulation scheduling, and Unreal tests. |
| Particles | Navigation fixtures and host adapter, prediction, update, and bounded modes. |
| Negative evidence | Coverage adapter, exhaustion policy, and exclusion tests. |
| Verification | Benchmarks, Insights, replay evidence, and final report. |

Use the investigator → sole editing implementer → static reviewer workflow. Freeze a buildable diff at each checkpoint. Review data ownership, truth isolation, determinism, capacity, and fallback before acceptance. Keep commits scoped with `AI-13` subjects and explanatory bodies if implementation starts on the verified branch.
