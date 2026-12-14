# NexusVision implementation plan

**Status** Proposed for `AI-11`, starting from NexusAttention commit `6eda3ad`. This branch covers roadmap item 16. Foliage volume baking and transmittance marching are item 17. Tracks and beliefs are item 18. [Reference build order](Reference/20-roadmap/build-order.md#ordered-list-first-20-work-items)

## Purpose and scope

`NexusVision` decides which observer–target pairs to test, which body points to trace within a shared budget, and how the resulting evidence changes detection over time. One `VisPair` record owns the current evidence and detection state for a pair. The perception host can consume stage transitions and freshness for later handoff to attention and beliefs. [Vision scheduling](Reference/02-perception/vision-candidates-and-rays.md) · [Detection stages](Reference/02-perception/vision-detection-stages.md)

Ship a standalone C++20 scalar core inside a registered Unreal Runtime module. Use a portable ray batch contract and a scripted test adapter from the start. Use a small scene fixture to test segment semantics. A future live adapter can issue Unreal line traces or Box3D segment queries. Keeping scene access behind that boundary allows the core to run without Unreal, Box3D, UObjects, or a live world. Live gameplay adapters, foliage baking, smoke and fog marching, animation integration, and belief updates follow separately.

```text
Observer and target snapshots → bounded candidate selection → due-point scheduler
    → portable ray batches → physics adapter → generation-safe results
    → per-point evidence → VisPair detection → approved observations
```

## Phase 0 — Freeze the contracts and test fixtures

1. Define units, stable entity handles with generations, monotonic simulation time, request sequence numbers, and snapshot ownership. Give the AI thread exclusive ownership of candidate, scheduler, and `VisPair` state. Adapters return bounded batches of copied results. Workers never mutate pair state.
2. Write down what the API accepts for observers, targets, normalized view orientation, body points, engagement priority, and light or contrast. Keep pose input, exact sample points, and raw ray results within perception. Define the approved output fields such as opaque observation ID, stage, freshness, and permitted sensory estimates. [Truth boundary](Reference/03-memory-beliefs/truth-leak-guards.md)
3. Freeze hard caps for observers, targets, active pairs, body points, candidate visits, rays per frame, and outstanding batches. Use the reference near/far candidate defaults of 12/4 as configurable starting values. Apply checked size arithmetic before reserving storage. Prepare new settings atomically and retain the prior valid state if preparation fails.
4. Define deterministic order for observers and targets, admission at capacity, ray priority ties, result application, and published transitions. Keep deterministic replay tied to the same input snapshots and result availability per tick. Specify explicit statuses for invalid input, full buffers, unavailable adapter, and late results.
5. Freeze hand-authored fixtures for clear and blocked sight, a visible chest with a blocked head, a disappearing target, a closing door, sparse and dense crowds, exact threshold boundaries, and a delayed adapter. Record expected schedules and stage transitions before optimizing.

**Gate** Every cap has a defined full behavior. The profile, snapshot, output, and ownership contracts can be tested without an engine.

## Phase 1 — Register the Unreal module and build the portable core

1. Add `Source/NexusVision/NexusVision.Build.cs`, the runtime descriptor in `NexusAI.uplugin`, and the private module bootstrap. Follow NexusAttention’s C++20, precise floating-point, no-unity/no-PCH, and standalone export conventions. Export cross-module entry points with `NEXUSVISION_API` and verify their use from `NexusAITests`.
2. Organize public headers under `Public/Vision/` with dedicated enum and struct folders. Keep Unreal type prefixes on C++ types and omit them from filenames, for example `VisionProfile.h` and `VisionStage.h`. Keep candidate selection, scheduling, and detection under corresponding private folders.
3. Add `Tests/Standalone/Vision/` with a CMake library, fixture target, tests, and a standalone benchmark target. Use strict floating-point settings and an independent scalar reference for selection and detection. Reuse the NexusAttention allocation-probe pattern. [Module convention](../Source/NexusAttention/NexusAttention.Build.cs) · [Portable build convention](../Tests/Standalone/Attention/CMakeLists.txt)
4. Allocate observer pair slots, candidate scratch, ray request/result buffers, and in-flight slots at preparation. Keep live count separate from capacity. Use caller-owned spans or prepared buffers for batch input and output, with explicit capacity reporting.

**Gate** A standard C++20 build compiles without Unreal headers, a separate Unreal consumer can link the public API, and preparation failure preserves the previous valid configuration.

## Phase 2 — Build bounded candidate selection

1. Consume host spatial candidates through a portable view or provider. Start with a simple deterministic fixture provider. Reuse the host spatial index in gameplay integration. Query near the observer before performing expensive per-target work.
2. Reject invalid or stale handles, self-pairs, out-of-range points, and out-of-FOV candidates. Compare squared range and precompute angular thresholds. Use a signed FOV comparison so profiles with wide peripheral vision work behind the head axis. Validate zero-length vectors, unit conventions, and exact range or zone boundaries.
3. Apply cheap horizon or room-connectivity prefilters only when the host can supply reliable evidence. Missing data skips the prefilter. Limit candidate visits as well as retained results so one crowded cell cannot turn into an unbounded scan. Use a stable traversal or continuation and expose deferral separately from rejection. Give engaged pairs a direct path into the bounded selection.
4. Select the best K candidates using the existing threat, angular size, motion, and FOV priorities. Start with an allocation-free scalar selection and a stable observer/target tie-break. Compare against full sorting in a reference fixture, then measure a small sorted buffer or bounded heap before choosing a faster backend.
5. Manage pair creation, eviction, and observer/target removal. Keep engaged pairs prioritized, retain only bounded active state, and invalidate old pair references on eviction. Support tier changes with deterministic state preservation. Leave live squad-centroid feeds for the host, with a synthetic far-tier fixture in this phase.

**Gate** Exhaustive fixtures match the reference top K whenever the entire input fits the visit budget. Overload is deterministic, reports deferred work, and stays within configured visit and pair caps.

## Phase 3 — Schedule rays under a global hard cap

1. Track per-pair refresh deadlines and a rotating body-point cursor. Seed normal refresh rates from the reference by stage and tier. Prefer chest/head samples for first sight and rotate the remaining points according to the profile. Let missing pose fall back to a validated chest point. [Ray refresh policy](Reference/02-perception/vision-candidates-and-rays.md#refresh-rates)
2. Use a single host-frame ray budget across staggered perception work. Derive a configurable engaged reserve from refresh rate and rays per refresh. Spend it on due engaged pairs in oldest-deadline order, then distribute the remaining work by priority. Borrow unused reserve for regular work. Break ties deterministically by observer, target, and point.
3. When engaged demand exceeds total capacity, honor the hard cap and count missed engaged deadlines, deferred rays, and pair age. Defer ordinary work by policy. Budget exhaustion never fabricates a visibility sample or advances an untested point’s freshness.
4. Batch accepted rays into prepared request storage. Keep cold diagnostics separate from the hot priority and request data. Decide whether to retain a due list or scan bounded active pairs using benchmark evidence. Test that catch-up after a long gap cannot produce an unbounded burst.

**Gate** No sequence exceeds the global ray cap. Feasible engaged load meets its configured refresh floor. Overload is deterministic and visible in counters. Per-point rotation and output order replay identically.

## Phase 4 — Implement the asynchronous ray port

1. Define a portable batch interface for submit, completion, cancellation, and acknowledgement. Adapters agree on units, segment start/end, endpoint tolerance, self and target filtering, start-inside behavior, and collision categories. An occluder hit must belong to the segment before the target sample under that tolerance.
2. Use explicit result statuses for clear, blocked, failed, and cancelled. A missing result remains pending until timeout or completion. Solid-blocked evidence maps to zero point visibility and clear evidence maps to one in this slice. Keep the attenuation input extensible for the later foliage module.
3. Tag each request with the observer and target generations, pair-slot generation, point ID, submit tick, and request sequence. Consume completed batches in canonical order on the owner thread. Discard duplicates, expired results, results for retired pairs, and per-point results superseded by a newer sample. Preserve the observed sample tick when updating evidence age.
4. Recycle a slot only after result consumption or cancellation acknowledgement. Define shutdown and adapter suspension so late callbacks cannot write into freed buffers. A saturated in-flight pool defers submissions and reports backpressure. Failed submit leaves earlier evidence intact. [Asynchronous ticket lifetime](Reference/01-core-runtime/tickets.md)
5. Implement a scripted adapter for clear/blocked responses, delayed completions, cancellation, and shuffled delivery. Add segment fixtures for self hits, target filtering, blockers at endpoints, start-inside cases, and degenerate segments. Later live Unreal and Box3D adapters must pass the same contract tests and report their own allocations and timing.

**Gate** Stale or reordered completions cannot update the wrong pair or overwrite a newer point sample. Failure, cancellation, pool exhaustion, and shutdown preserve memory safety and visibility semantics. Replay matches for the same result availability per tick.

## Phase 5 — Implement VisPair evidence and detection

1. Store point evidence and age separately per sample, with a cooked profile for point weights and time-to-live. A chest test updates only the chest. Let pending or untested points age from their last observation. In the first slice, depend on expiry and fresh traces rather than long-lived static reuse without a world-invalidation signal.
2. Compute weighted visibility from the point evidence. Use the reference gain factors where the input is available and document neutral defaults for omitted modifiers. Recompute weighted visibility when a sample changes or an age boundary is crossed. Keep advancement and expiry on the simulation clock, including when a pair receives no new rays.
3. Advance a clamped, elapsed-time detection accumulator. Seed the reference thresholds for `Glimpse`, `Noticed`, `Identified`, and `Recognized`. Add downward hysteresis, minimum hold, stage-dependent decay, and recognition gates for distance and evidence. Define threshold equality, transition order on multi-stage jumps, and behavior after a long pause. Avoid retroactive accumulation from delayed results. [Detection and thresholds](Reference/02-perception/vision-detection-stages.md#detection-gain)
4. Preflight bounded transition output before mutating detection state, or reserve enough transition slots for the documented per-update maximum. Define how transitions reach the host without leaking world truth. Keep recognition and downstream observation semantics identical across adapters.
5. Add reference fixtures for clear/partial occlusion, blocked and expired evidence, narrow and wide FOV, repeated threshold oscillation, delayed and stale evidence, and update-rate changes. Compare time-to-stage under equivalent evidence and elapsed time. Include removal, respawn, and tier promotion cases.

**Gate** The same evidence produces the same stage transitions and approved outputs across repeat runs. Exact thresholds, hysteresis, decay, missing evidence, and recognition gates have independent tests.

## Phase 6 — Benchmark, profile, and verify

1. Build allocation and capacity tests that exercise steady state, dense discovery, maximum caps, pair churn, a delayed adapter, and queue saturation. Assert zero allocations after preparation for the core. Report reserved bytes, selected candidates, maximum candidate visits, active pairs, scheduled rays, outstanding slots, and result age.
2. Run an engine-free Release benchmark for sparse/open scenes, dense crowds, frequent solid occlusion, engaged overload, and delayed/backpressured adapters. Include 100 near plus 500 far observers alongside smaller and saturated cases. Report P50/P95/P99 for candidate gathering, selection, submit handoff, result application, and detection. Hold backend cost separate from orchestration cost.
3. Add optional, `#if`-guarded Unreal Insights scopes and counters for those stages, including deferred rays and missed engaged deadlines. Capture baseline timing with tracing disabled. Use opt-in captures to isolate hotspots and compare a representative live trace when a real adapter is connected. Keep diagnostic scope overhead distinct from measured runtime.
4. Treat the reference values of 1,500 rays per frame, candidate selection at or below 0.2 ms on the AI thread, and ray work at 1.2 ms average / 2.0 ms peak core-time as targets. Report measured results and effective frame cadence separately. Defer SIMD, static ray reuse, and scheduling complexity until profiling shows a material hotspot. If a candidate optimization wins, verify output parity, resource bounds, and tail latency before keeping it. [Vision budgets](Reference/02-perception/vision-candidates-and-rays.md#budgets) · [Shared AI budgets](Reference/16-performance/budgets.md)
5. Run portable Debug and Release builds and CTest first. Then run the Unreal Development Editor build and scoped `NexusAI.Vision` automation. Check module linkage from another module, adapter failures, deterministic replay, hot-path allocations, and the truth boundary. Run the profiling automation with tracing enabled and the normal automation with tracing disabled.

**Gate** Portable and Unreal verification pass. The report lists footprint, exact replay parity, P50/P95/P99 by workload, budget targets, and which live-backend claims still need a gameplay capture.
