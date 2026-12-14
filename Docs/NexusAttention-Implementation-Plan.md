# NexusAttention implementation plan

**Status** Proposed plan for `AI-10`. Covers attention, salience, and reflexes in roadmap item 15. Vision is item 16. [Reference build order](Reference/20-roadmap/build-order.md#ordered-list-first-20-work-items)

## Purpose

`NexusAttention` decides which arrived sensory cues a listener notices, which trigger a body reflex, and when each response becomes eligible. It uses attention state, salience, focus, and habituation to distinguish a relaxed guard orienting to a distant sound from a focused listener who registers it without turning. Acute startle can bypass focus. [Attention and reflexes](Reference/02-perception/attention-salience-reflexes.md#purpose)

Deliver an Unreal runtime module with a standalone C++20 core. Hearing retains ownership of propagation, arrival, and audibility. The perception host supplies listener snapshots and sensory cues, applies due reflex commands, and interprets due cognitive cues before publishing uncertain percepts to beliefs. Utility, HFSM, and HTN consume approved outputs through their existing integration points. [Perception pipeline](Reference/02-perception/perception-overview.md#concepts) · [Truth boundary](Reference/03-memory-beliefs/truth-leak-guards.md#allowed-truth)

```text
NexusHearing -> arrived, audible cue -> perception-owned cue adapter
                                     -> NexusAttention score + admit
                                     -> reflex queue -> body command adapter
                                     -> cognitive queue -> interpretation -> beliefs
```

The first vertical slice uses synthetic hearing cues and a headless integration fixture with real `NexusHearing` output. Live spatial, ambient, equipment, and localization feeds follow the hearing integration plan. Keep cognitive classification and localization, stimulus-response rules, squad facts, and animation mapping in their owning layers. [Hearing follow-on work](NexusHearing-Implementation-Plan.md#3-follow-on-integration) · [Sound localization](Reference/02-perception/sound-localization-error.md#purpose) · [Stimulus response profiles](Reference/02-perception/stimulus-response-profiles.md#purpose)

## Contracts and ownership

| Contract | Proposed contents |
| --- | --- |
| Stable work identity | Listener ID plus generation, modality, and a stable cue ordinal. The hearing adapter derives an ordinal from the canonical bus frame and row. Retrying the same host request preserves identity. |
| Cue | Physical arrival in simulation microseconds, sensory category, SNR or a modality-specific strength input, optional bounded direction and estimated distance, and an explanation factor from a frozen belief snapshot. The first adapter supports hearing only. Invalid or masked reception results never become cues. |
| Listener snapshot | Simulation sample time, generation, normalized focus strength, optional focus and listener heading, arousal, cognitive load, and host-supplied traits needed for latency. Positive values and units are configured explicitly. Missing focus becomes diffuse attention. |
| Profile | Immutable validated thresholds, a single focus cone, bounded category factors and curves, habituation recovery and increment, startle limits, latency bounds, and per-tier policy. Host maps authored assets to these portable values. |
| Listener state | Per-category and direction habituation, a monotonic state timestamp, and bounded admission and delay storage. Profile and listener bindings are generation-safe. |
| Outputs | A reflex descriptor for the body adapter, a delayed cognitive cue for perception, and diagnostic statuses and counters. Gameplay output can carry a coarse direction; only the perception-owned cognitive path can resolve its opaque cue key. |

**Time and identity.** Store unsigned 64-bit simulation microseconds. The host submits arrived cues using a monotonic observation tick. Preserve physical arrival even when observation is late. Validate listener generation and time before mutating state. Define a finite input cap and canonical buffer ordering. Preflight overflow, invalid profiles, duplicate cue keys within a listener tick, and insufficient scratch or output capacity before mutation. The host ensures submit-once across ticks and retries a failed request as a unit. Record snapshots, profile revisions, and offered cues for replay. [Determinism and ordering](Reference/01-core-runtime/determinism-and-rng.md#ordering-rules-decision-c)

**Coordinate and truth boundary.** Use metres, unit directions, and a listener-relative horizontal heading derived by perception. Missing or vertically degenerate direction has explicit semantics. The adapter supplies a bounded sensory estimate or body-orienting cue and retains the details needed for later localization in perception. Public outputs consumed by gameplay or decisions cannot expose an exact source position, source actor handle, raw stimulus payload, or access to the cue lookup. Belief-based explanation is supplied by the perception host. World, ECS, and blackboard lookups stay in their adapters. [Truth-leak guards](Reference/03-memory-beliefs/truth-leak-guards.md)

**Thread ownership.** One writer owns one listener state and both of its queues. Distinct listeners can be partitioned across workers using immutable input snapshots and disjoint output spans. Join and merge by stable listener and cue keys, independent of completion order. Start with a serial oracle. Prepare all bounded storage before runtime, including any deduplication and selection scratch. Release operations preserve queues if the provided output span cannot hold the full eligible result set for that request.

**Source layout.** Use `Source/NexusAttention/Public/Attention/` for exported API and portable data, with `Data/Enums/` and `Data/Structs/`. Keep scoring, listener state, and queue implementation under matching folders in `Private/Attention/`. Put one struct or enum per file and keep Unreal prefixes on types, with filenames such as `AttentionProfile.h` and `AttentionBand.h`. Use `Tests/Standalone/Attention/` for the C++20 test and benchmark targets.

## Phase 0 — Freeze fixtures and semantics

1. Define ranges, units, ownership, failure precedence, and profile validation in the public API comments. Use normalized `[0,1]` inputs for arousal, focus, cognitive load, and habituation. Validate finite geometry, profile factors, latency limits, curve order, category bounds, and configured capacities. Represent missing values explicitly.
2. Seed a fixture profile from the reference defaults. Notice uses `0.15`. Orientation interpolates from `0.35` at relaxed to `0.75` at combat. Recovery starts at `45 s`. Use the reference latency bands of `100–250 ms` reflex and `300–1000 ms` cognitive, with near/far inbox starting points of 16/4 slots. Treat category and startle defaults as profile data. [Reference parameters](Reference/02-perception/attention-salience-reflexes.md#parameters) · [Perception parameters](Reference/02-perception/perception-overview.md#parameters)
3. Freeze strict notice and orient comparisons and inclusive focus-cone membership. Define direction quadrants by a listener-relative heading and fixed boundary ties. Unknown direction receives neutral focus gain and supplies no direction-specific habituation update.
4. Implement hand-calculated oracle fixtures first. Freeze cases for diffuse focus, rear focus penalty, known allies, repeated cues, and close startle.

**Gate** Every numerical boundary and missing-input rule has an expected result that can be calculated independently. Default values and values chosen for the fixture are labeled separately.

## Phase 1 — Implement scalar salience and reflex bands

1. Compute raw salience as the product of category prior, onset, SNR response, proximity, novelty, and explanation. Use authored, bounded factors and deterministic piecewise-linear curves where needed. A belief-explained ally cue uses an explicit profile multiplier such as the reference `0.1`. Replaying an incorrect belief must reproduce the original decision.
2. Determine focus membership by comparing the direction dot product to the precomputed cone cosine. Apply the reference inside bonus and outside penalty with cognitive load. Clamp the outside gain at zero to prevent negative salience. Keep raw and effective salience separately for diagnostics and startle.
3. Classify in priority order as startle, orientation, cognitive notice, or no response. Check startle against raw salience and category proximity before focus. Require a usable distance estimate for a proximity-triggered startle. If the cue carries an interval, require its upper end to satisfy the configured limit. Orienting can also admit a cognitive cue. Far-tier fixtures may emit a reduced cognitive/state cue according to profile policy and omit animated reflexes.
4. Implement scoring as a pure function of cue, frozen listener snapshot, profile, and recovered habituation. Record the branch selected and component values in optional test diagnostics.

**Gate** The scalar oracle and production outputs agree on all fixture scores and response bands. Exact threshold equality does not emit that band. Strong rear focus suppresses an ordinary reflex, while a qualifying startle bypasses focus. [Salience and reflex bands](Reference/02-perception/attention-salience-reflexes.md#reflex-bands)

## Phase 2 — Add bounded listener state and inbox admission

1. Store habituation by prepared category slot and listener-relative direction quadrant. Recover from the last update in simulation time and saturate increments. Use a fixed-width state representation with explicit rounding. Validate elapsed-time and multiplication bounds. Verify a long idle advance and equivalent shorter advances recover to the same effective value.
2. For each host tick, use one recovered state snapshot for scoring so same-tick stimuli cannot change each other's scores based on traversal order. After successful processing, apply deterministic updates from each unique valid arrived cue, including below-notice cues. Aggregate per bucket, commit once, and make retries unable to double-update. Unknown direction leaves bucket state alone.
3. Use bounded inbox admission. Rank by effective salience, physical arrival, and stable cue key, with the highest score first and earlier arrival and lower stable key breaking ties. Rank a qualifying startle by the greater of raw and effective salience in the shared inbox so focus cannot suppress its admission priority. Use raw salience when that startle competes for reflex queue capacity. Drop or replace the lowest-ranked record and record a reason. Keep ingress-cap failure separate from normal salience shedding.
4. Reset state explicitly at listener generation turnover and profile rebind. A stale cue cannot accrue habituation or generate an output for a respawned listener. Keep arousal and focus supplied by the host initially. Add time-based local arousal or startle state only with an explicit reference-backed update policy and replay tests.

**Gate** Queue and profile caps are enforced without hot-path allocations. Permuted input, worker partitions, overflow ties, and retries produce the same retained keys and state. Repetition fades within its own category and quadrant, recovers over elapsed time, and leaves unrelated buckets stable. [Habituation and overflow](Reference/02-perception/attention-salience-reflexes.md#failure-modes--fallbacks)

## Phase 3 — Schedule reflex and cognitive release

1. Compute deterministic latency from the profile and frozen inputs. Begin with fixed latency values and deterministic modifiers. Add variation only if an authored profile calls for it, with counter-based RNG keyed by listener generation, cue identity, and lane. Arrival and scoring use the declared simulation snapshots. [Latencies](Reference/02-perception/attention-salience-reflexes.md#latencies) · [RNG streams](Reference/01-core-runtime/determinism-and-rng.md#rng-streams)
2. Compute `ReadyUs = checked_add(PhysicalArrivalUs, LatencyUs)` separately for each path. Check conversion and time overflow before insertion. Release a queued item only when `NowUs >= ReadyUs` and the listener generation is current. A late intake becomes eligible at its first processing opportunity after the deadline, so timestamps are preserved and waiting never introduces a second acoustic travel delay.
3. Give reflex and cognitive delayed outputs independent bounded capacities. Sort due work by ready time and the stable key. Use the same deterministic weakest-item rule for overflow, and measure dropped, replaced, released, expired-generation, and deferred entries per path. An orient cue admitted to both paths produces two independently timed records. Once one path is delivered, later capacity pressure cannot retract it.
4. Drive near-tier reflex service at 60 Hz and cognitive service at 30 Hz staggered in the fixture. The host owns cadence and application of body commands. Allow only the reference startle interrupt bit to request a plan-level interruption through the host's policy. Keep ordinary orienting scoped to the body layer.

**Gate** Tests cover exact deadline equality, late intake, clock regression, unsigned overflow, equal ready times, separate lane saturation, output-span failure and retry, and listener reuse. No response occurs before physical arrival plus its path latency.

## Phase 4 — Wire a headless hearing-to-attention slice

1. Adapt `NexusHearing` propagation and reception results into owned attention cues on the first eligible perception tick. Preserve work identity and physical arrival. Supply fixture direction/distance estimates and belief explanation explicitly. Consume only heard results. Keep adapters and cross-module dependencies outside the attention core.
2. Run a fixed-tick fixture across ambient, rear shot, nearby startle, masked footstep, and forward priming scenarios. Verify only behavior implemented in this slice. Later response-profile effects, squad jobs, and belief fact changes remain in the corresponding modules. [Reference scenario matrix](Reference/02-perception/attention-salience-reflexes.md#scenario-matrix-reference-behaviour)
3. Replay the same recorded inputs with 1, 2, 4, and 8 worker partitions and shuffled completion order. Compare semantic fields and canonical output/state digests. Verify that absent, unheard, or stale cues cannot produce commands, and that cognitive output depends only on the supplied uncertainty and snapshot.
4. Check modeled reflex and cognitive latency histograms across at least 32 fixed seeds for the reference scenarios. Seeded fixture variation can exercise a profile even when the scoring kernel has no RNG.

**Gate** Real hearing results drive the expected delayed outputs, and replay is invariant across tested partitions. The fixture proves truth isolation and bounded capacity behavior before any live ECS adapter exists.

## Phase 5 — Register Unreal module and verify performance

1. Add `NexusAttention.Build.cs`, `Private/NexusAttentionModule.cpp`, and the Runtime entry in `NexusAI.uplugin`. Follow `NexusHearing` for C++20, precise FP, and `NEXUSATTENTION_API` shared/export/static handling. Keep only the module bootstrap dependent on Unreal Core. Add `NexusAITests` private dependency and a scoped `NexusAI.Attention.ModuleLink` test that calls the API across the module boundary.
2. Build standalone Debug and Release. Run the independent oracle, bounded state/delay and concurrency tests, sanitizers on supported toolchains, and Unreal Win64 Development Editor build plus automation. Verify recorded same-build replay. Document any measured toolchain-boundary differences before claiming bit-exact replay across platforms.
3. Add a standalone benchmark before optimizing. Compare idle/diffuse listeners, focused near crowds, repeated habituation, and a burst saturating both lanes. Include reference scales of roughly 100 near and 500 far listeners where useful. Report P50/P95/P99/max, per-stage scoring and admission time, queue push and release time, late/deferred/dropped counters, storage per listener, and allocations after preparation. Keep preparation and fixture costs visible. Use guarded optional Unreal Insights instrumentation only for UE profiling.
4. Interpret the reference budget correctly. The cognitive perception stage has **0.6 ms average and 1.0 ms peak on the AI thread**, shared by perception work. Record standalone baselines and measure the actual share under representative live traces before declaring budget compliance. Optimize only measured bottlenecks and rerun deterministic parity after each change. [Performance budget](Reference/16-performance/budgets.md#budget-a-ai-thread-breakdown)

**Gate** Portable and Unreal verification pass. Benchmark results are reproducible and distinguish standalone costs from live budget claims.

## Follow-on work

| Work | Prerequisite |
| --- | --- |
| Connect live heard-cue delivery and listener snapshots, including removal and respawn | Verified hearing adapter and generation-safe arrival queue |
| Localize and classify cognitive cues, then publish uncertain percepts to beliefs | Deterministic two-path outputs and approved percept schema |
| Wire animation, body commands, HFSM event bits, and authored response profiles | Verified reflex output protocol and truth isolation |
| Adapt vision stage changes, smell, and other modalities | Common cue contract and a measured modality-specific strength mapping |
| Tune profile curves and lane capacities from live traces | Instrumentation and representative scenarios |
