# NexusHearing implementation plan

**Status** Proposed technical plan. The stimulus bus is integrated on `main` through PR #8. This plan covers the outdoor hearing portion of roadmap item 15. [Build order](Reference/20-roadmap/build-order.md#ordered-list-first-20-work-items)

## Module purpose

`NexusHearing` turns a sound and a listener position into a **received sound level and a physical arrival time**. Its reception layer then determines whether that listener hears the sound given a supplied noise floor and hearing profile. The standalone C++20 core takes plain numeric inputs, so its outputs can be reproduced from recorded inputs and tested with synthetic terrain. It sits inside the perception boundary. Its intermediate results feed later localization, attention, and sensory delay work. [Hearing propagation](Reference/02-perception/hearing-propagation.md#purpose) · [Hearing reception](Reference/02-perception/hearing-reception-masking.md#purpose) · [Perception overview](Reference/02-perception/perception-overview.md#concepts)

```text
NexusStimulusBus
  -> perception intake copies sound values from a consumer lease
  -> host supplies candidate listeners and optional terrain samples
  -> NexusHearing evaluates distance, attenuation and arrival per pair
  -> host releases arrivals by simulation time
  -> NexusHearing evaluates audibility for the listener
  -> localization, attention and delay produce percepts for beliefs
```

**First milestone** Deliver outdoor scalar propagation, optional terrain loss, and a deterministic bounded batch path through a headless bus fixture. **Second milestone** Add stateless outdoor reception and verify the full sound-to-heard-candidate path. The live perception adapter, dynamic listener state, and localization are separate integration work.

## 1. Contracts and module structure

### Inputs and results

| Contract | Proposed contents |
| --- | --- |
| `FHearingConfig` | Maximum category and pair counts, permitted numeric ranges, terrain policy, and a positive reference distance in metres. Use 1 m and 343 m/s for the initial reference model. |
| `FHearingCategory` | Numeric category ID, band, inclusive hard range in metres, atmospheric loss in dB/m, and diffraction loss in dB. Supply Low, Mid, and High through data. Use the reference Low and High values as starting fixtures. Require explicit Mid data. |
| `FHearingSound` | Emission time in simulation microseconds, category ID, source position in metres, and nominal source strength in dB at 1 m. Keep source identity, raw payload, and coalescing metadata with perception intake. |
| `FHearingPair` | Sound, a listener position from a frozen snapshot, and optional per-pair terrain and ground-loss facts. Use a generation-safe listener key in the host work record for delayed delivery. |
| `FHearingPropagationResult` | Explicit status, physical arrival time, received level, and the band for valid propagation. Track terrain quality in diagnostics or a result flag. |
| `FHearingReceptionInput` | Propagation result, listener threshold, per-band modifier, and named floor components supplied by the host. |
| `FHearingReceptionResult` | Explicit status, effective noise floor, SNR, and audibility. This is perception-internal data. Localization owns the later direction cone, estimated range, classification and confidence. |

Use fixed-width IDs and timestamps and portable three-coordinate values. Resolve category ID through an immutable table. Copy and validate configuration before publishing a prepared evaluator. Construct a candidate configuration and preserve the current evaluator if preparation fails. Own the prepared data for the duration of all evaluations. Define input and output spans explicitly, with results valid only for the corresponding request. [Propagation data and parameters](Reference/02-perception/hearing-propagation.md#data) · [Reception data](Reference/02-perception/hearing-reception-masking.md#data)

### Proposed files and entry points

```text
Source/NexusHearing/
  NexusHearing.Build.cs
  Public/Hearing/
    HearingApi.h
    Hearing.h
    Data/Enums/
    Data/Structs/
  Private/
    NexusHearingModule.cpp
    Hearing/Propagation/
    Hearing/Reception/
Tests/Standalone/Hearing/
Source/NexusAITests/Private/Hearing/
```

- Expose `FHearing::Initialize`, `EvaluatePair`, and `EvaluateBatch` with grouped arguments, explicit statuses, and caller-supplied output storage. Add the reception entry point after propagation passes its gates. Allocate prepared configuration and any fixture scratch at setup.
- Keep the kernel and portable test target free of Unreal types and headers. Follow the existing C++20 module and standalone export pattern. Apply `NEXUSHEARING_API` to public out-of-line entry points. Structure optional Unreal registration and automation as in `NexusStimulusBus`. [Portable module rules](../Source/NexusStimulusBus/NexusStimulusBus.Build.cs) · [Export pattern](../Source/NexusStimulusBus/Public/StimulusBus/StimulusBusApi.h)
- Put Unreal or ECS conversion at a perception-owned adapter. The hearing kernel has independent plain-value input types. Only the headless integration fixture needs to link the bus and hearing libraries initially. Check production dependencies so decision, belief, and UI-facing game logic cannot reach exact acoustic data through the hearing kernel. Allowlist any future truth-bearing adapter deliberately. [Truth-leak guards](Reference/03-memory-beliefs/truth-leak-guards.md#build-time-guards) · [Existing bus dependency check](../Tests/Standalone/StimulusBus/CheckTruthIsolation.cmake)

## 2. Step-by-step phases

### Phase 0 — Freeze units, ownership, and error policy

1. Confirm the adapter's source and listener coordinate units and world-up convention. Normalize to metres before constructing hearing inputs. Cover the conversion with a fixture. The bus vector itself carries plain scalars. [Bus input declaration](../Source/NexusStimulusBus/Public/StimulusBus/Data/Structs/StimulusInput.h)
2. Bind `FStimulusInput::Strength` to nominal dB SPL at 1 m for supported sound categories. Resolve any authored default before emission. Treat event strength as authoritative. Use `SimTimeUs` as emission time, including coalesced events whose emission precedes batch publication. Keep the representative position and count supplied by the producer. [Stimulus contract and fields](Reference/02-perception/stimulus-bus.md#the-stimulus-event-contract)
3. Freeze statuses for unknown category, invalid input, out of range, missing required terrain, time overflow, exceeded batch cap, and insufficient output. Distinguish a valid pair whose sound is too weak from a pair the evaluator could not process. Validate finite coordinates, source levels and loss terms, valid bands, unique category IDs, and positive bounded ranges.
4. Set precise floating-point behavior for the reference kernel. Require exact replay for the same supported build and inputs across worker counts and input partitions. Test numeric tolerances across compilers and explicitly document any time-rounding differences at numeric boundaries before claiming cross-platform replay parity. [Determinism reference](Reference/01-core-runtime/determinism-and-rng.md#responsibilities--non-goals)

**Gate** Written conventions, fixture category table, and reviewed status semantics. A source at 100 cm in an adapter that supplies centimetres becomes 1 m in the kernel.

### Phase 1 — Implement scalar outdoor propagation

1. Calculate the source-to-listener distance with validated inputs and sufficiently wide intermediates. Reject the pair when distance exceeds the category's inclusive hard range. Use squared distance for the inexpensive rejection when the configured bounds make it safe. Test the value exactly at the range cap and just beyond it.
2. Apply the reference spreading law with a 1 m near-source clamp on the logarithm. Apply atmospheric loss over the actual distance. Subtract the caller-supplied ground and vegetation loss and any terrain diffraction. Use 0 dB for explicitly flat fixtures. Keep losses expressed as positive dB amounts. This convention interprets event strength as the nominal 1 m reference before path terms are applied. [Loudness model](Reference/02-perception/hearing-propagation.md#loudness-model)

   ```text
   SpreadDb   = 20 * log10(max(DistanceM, 1 m) / 1 m)
   ReceivedDb = SourceDbAt1m - SpreadDb - AbsorptionDbPerM * DistanceM
                - GroundLossDb - VegetationLossDb - DiffractionLossDb
   ```

3. Compute physical arrival from the emission timestamp. Round the travel delay up to whole microseconds. Check the conversion to the timestamp representation and the addition to the emission time. At zero distance, arrival equals emission. Use simulation time exclusively.

   ```text
   TravelUs  = ceil(DistanceM * 1,000,000 / 343)
   ArrivalUs = checked_add(EmissionUs, TravelUs)
   ```

4. Add an independent scalar oracle and hand-computable fixtures. With zero extra loss, doubling distance costs approximately 6.02 dB. A distance of 343 m adds 1,000,000 µs, provided the category range permits it. Compare each reported field, including statuses and invalid-result states. [Speed-of-sound reference](Reference/02-perception/hearing-propagation.md#speed-of-sound-and-bullet-crack)

**Gate** Analytic, boundary, and randomized tests pass. Fixed loss terms are monotonic with distance. Coincident and near-source events produce finite results. Very large timestamps fail cleanly when arrival would overflow.

### Phase 2 — Consume outdoor terrain facts

1. Define a small horizon sample and quality indicator for one pair. The host resolves the listener cell and the azimuth sector toward the source from a frozen terrain view. Pass the chosen horizon elevation, hidden margin, and provisional or missing status as plain data. Cover sector wrapping and exact sector boundaries in the adapter contract. The terrain reference uses 16 directions and a strict below-horizon test. [Terrain horizon layout and comparison](Reference/06-spatial-reasoning/terrain-analysis.md#uses-of-the-horizon-test)
2. Compare the source elevation from the listener against that horizon minus the configured margin. Apply category diffraction only when terrain hides the source. For identical horizontal coordinates, skip horizon diffraction because the azimuth sector is undefined. Retain the direct-distance loss and travel time. Track this classification separately from a missing terrain sample.
3. Treat flat mode as explicit zero diffraction. In terrain mode, return `MissingTerrain` for a missing or provisional required sample unless the caller explicitly configures a distance-only fallback. Mark fallback results and count them so incomplete streamed terrain stays visible in tests and profiling. Test flat, clear, blocked, equal-to-margin, provisional, and missing samples. [Outdoor propagation](Reference/02-perception/hearing-propagation.md#outdoors-terrain-occlusion-in-o1) · [Provisional terrain cells](Reference/06-spatial-reasoning/terrain-analysis.md#failure-modes--fallbacks)

4. Add a clear-plains fast path when the frozen terrain provider certifies the entire source-to-listener path as clear of terrain diffraction. Keep distance, absorption, and any supplied ground or vegetation losses. A flat listener cell alone gives no such guarantee. Test a flat origin with a ridge farther along the path and stale or provisional coverage. Use the normal horizon or explicit missing-data policy whenever the clearance certificate is unavailable.

#### Configurable terrain cells and profile merging

- **Cell size belongs to the terrain provider.** Store origin, cell width and depth in metres, cell counts, and the snapshot generation. Validate positive finite dimensions and checked index arithmetic. Map world positions with documented half-open cell bounds. Use the same frozen mapping during replay. The terrain reference's 4 m cell is a starting point for detailed data. A hearing-specific plains profile can use **100 × 100 m** cells. Reserve finer cells or regions for ridges and other places where the skyline changes quickly. Keep the actual source and listener positions for distance attenuation and travel time. Grid resolution affects the terrain sample only. [Reference terrain parameters](Reference/06-spatial-reasoning/terrain-analysis.md#parameters)
- **Merge identical profiles first.** Compare all 16 quantized horizon angles and any acoustic loss values, sample coverage, or validity flags consumed by hearing. Give identical profiles one shared record and keep indexed lookup from each logical cell. A uniform tile can store one profile ID for the whole tile. Build the table in a stable cell order and preserve tile generation boundaries. Workers still resolve a cell and sector in bounded time from an immutable snapshot. The propagation kernel receives the same values with or without exact compression.
- **Make approximate merging opt-in.** For adjacent cells, require compatible validity and a configurable bound on the full group's per-sector horizon spread and on any merged acoustic loss differences. Compare the full group envelope so successive merges cannot accumulate unbounded error. Where the source elevation falls between the merged horizon bounds after applying the margin, use the finer sample when available. Any configured approximation there must be flagged and measured. Keep provisional cells distinct from complete cells and use finer coverage where ridges make the coarse profile disagree too often. Tune the approximation against representative maps before enabling it in gameplay.
- **Test resolution separately from compression.** Include a flat plains fixture at 4 m, an intermediate size, and 100 m, plus a ridge and a streamed tile boundary. Compare uncompressed and losslessly compressed results field by field at each cell size. For optional approximate merging, report occlusion disagreements and received-level error against the uncompressed grid. Compare coarse and fine grids separately to expose errors caused by cell size itself, including cases near the hearing threshold.

**Gate** A synthetic ridge reduces received level by the configured band loss. Clear and blocked pairs at the same distance have the same direct-path arrival timestamp in this approximation. The kernel consumes one selected sector per pair and the fixture performs zero raycasts. Exact profile sharing preserves every result and reduces stored terrain data on the uniform plains fixture.

### Phase 3 — Add bounded batching and a headless bus fixture

1. Implement a span-based batch evaluator over explicit sound–listener pairs. Check pair count and output capacity before writing. On request-level failure, preserve the caller's output. On a valid batch request, write one result per input slot, including statuses for rejected pairs. Reuse prepared categories and caller-owned buffers.
2. Candidate selection belongs to perception. Keep a bounded linear listener scan as the fixture oracle and add an occupied-bucket query over the same frozen listener snapshot. Cull a bucket only when the minimum squared distance from the source to its bounds strictly exceeds the category's squared maximum range. Check every surviving listener against the exact per-pair range rule. Tune listener bucket size independently of acoustic terrain cell size. Compare both paths at bucket edges and exact range limits. Canonicalize pairs by sealed frame ID, row ordinal, and stable listener key. [Reference candidate query](Reference/02-perception/hearing-propagation.md#runtime)
3. Partition canonical pairs into disjoint output ranges. Each worker reads the same frozen inputs and owns a distinct result span. The host joins before consuming results. Compare 1, 2, 4, and 8 partitions and shuffled completion orders with the scalar oracle. Keep time and worker completion order out of retention decisions. [Worker ownership and merge](Reference/01-core-runtime/threading-and-frame-timeline.md#parallel-for-rules)
4. In the integration fixture, acquire `FStimulusLease` on the single intake thread, filter supported outdoor sound rows, copy only the needed values into a bounded owned buffer, and release the lease on that thread before dispatch. Preserve the original emission time. Verify old payload offsets and spans are unnecessary after the copy by reusing the bus slot while hearing work consumes owned data. [Consumer contract](../Source/NexusStimulusBus/Public/StimulusBus/Consumer/StimulusConsumer.h) · [Lease lifetime](../Source/NexusStimulusBus/Public/StimulusBus/Consumer/StimulusLease.h)
5. Use a fixture-owned bounded ready queue keyed by arrival time and stable work ordinal. Release only entries with `ArrivalUs <= NowUs`. Keep computed arrival when intake is late. Use the generation-safe listener key to reject work for a removed or replaced listener. When the fixture queue fills, reject the incoming group as a unit and count the overflow. Keep the queue unchanged on that failure. This queue demonstrates the integration contract. The perception service owns the production queue, its recovery policy, and scheduling. The reference budgets propagation at 30 Hz and sensory release at 60 Hz. [Perception timing](Reference/02-perception/perception-overview.md#runtime)

6. Resolve each sound's category once and cache each listener's terrain cell lookup once per frozen snapshot. Read the correct sector for each pair and keep cache entries scoped to that snapshot and its terrain generation. Reuse prepared buffers and immutable shared profiles. Preserve per-pair status semantics when a category or terrain sample is unavailable.
7. Bound listener fan-out with a host-owned pair budget. The fixture rejects an over-cap request as a unit and counts it. A live adapter can defer or drop complete work items under a documented priority and stable tie-break, before worker partitioning. Record eligible, evaluated, rejected, deferred, and dropped pairs with latency to expose any change in hearing coverage.

**Gate** A real sealed bus batch produces identical propagated values for all tested partition counts. Output remains valid after lease release and slot reuse. The fixture proves no release before arrival, deterministic ordering at equal arrival, and rejection of stale listener generations.

### Phase 4 — Add stateless listener reception

1. Supply optional floor components for environment, nearby ambient sources, recent loud sounds, and the listener's own actions. Take the maximum of present components. Require an explicit environment floor or authorized configured fallback. Represent absence with an optional value or presence flag so missing data cannot silently act like 0 dB.
2. Compute SNR as received level minus the effective floor and the supplied modifier for the propagated band. Use the reference's strict threshold rule, where equality is inaudible. Document it because the reference's algorithm sketch uses a different comparison at equality. [SNR rule and floor components](Reference/02-perception/hearing-reception-masking.md#signal-to-noise) · [Reception pseudocode](Reference/02-perception/hearing-reception-masking.md#runtime)
3. For the end-to-end fixture, sample the listener's floor and modifier at the first processing tick at or after physical arrival. Record that snapshot in replay inputs. Treat this as a proposed integration decision so a loud event affects masking only after it arrives. Later neurological latency remains part of attention and sensory processing. [Perception pipeline](Reference/02-perception/perception-overview.md#concepts) · [Attention and latency](Reference/02-perception/attention-salience-reflexes.md#latencies)
4. Test threshold equality, different band modifiers, quiet versus noisy listeners, and one sound evaluated simultaneously for two listeners with different floors. Use caller-supplied recent sound and ambient floor samples in this slice. A later listener-state implementation can compute decay, consume ambient start/stop, and maintain salience inboxes.

**Gate** The same propagated sound can be heard by one listener and masked for another. Invalid and not-yet-arrived inputs produce no heard candidate in the fixture. Heard candidates stay in perception for localization.

### Phase 5 — Verify, benchmark, and package the standalone module

1. Run portable Debug and Release builds. Add deterministic replay fixtures, adversarial capacity cases, allocation checks after preparation, and a concurrent partition fixture. Run a thread sanitizer on a supported toolchain. Record unsupported configurations separately.
2. Benchmark scalar pair math and full batches with fixed seeds. Start with quiet, burst, mostly out-of-range, dense in-range, mixed bands, ridge occlusion, and missing-terrain cases. Use near and far listener populations from the reference as fixture scales. Measure actual event count, eligible and evaluated pair counts, outcome totals, P50/P95/P99/max, scratch and output bytes, and per-stage wall time. Compare 1, 2, 4, and 8 workers if the benchmark runs real workers. Record both wall time and summed per-worker core time. For terrain layouts, measure unique profile count, grid memory, bake time and lookup latency separately from the propagation kernel. Compare uncompressed and compressed layouts at the same cell sizes before assessing resolution tradeoffs. [Population and worker budgets](Reference/16-performance/budgets.md#budget-b-shared-workers-core-time-per-frame)
   Use three mandatory workload families. Run the same seeded events, listeners, and terrain snapshots through both the scalar oracle and each enabled optimization.

   | Workload | Comparison and acceptance |
   | --- | --- |
   | Flat plains | Compare 4 m, intermediate, and 100 m terrain cells. Measure profile sharing and the certified clear-path fast path separately. Validate field-wise parity with full evaluation on certified paths. |
   | Ridge-heavy terrain | Include lines across ridges, slopes, and streamed boundaries, plus sources near the occlusion and hearing thresholds. Measure fast-path coverage, lookup cost, and any audibility disagreements against a fine-grid reference. |
   | Dense crowds | Cluster near and far listeners and run burst events with mixed ranges. Compare occupied-bucket culling against the linear scan. Exercise the pair cap and report candidate counts, evaluated pairs, overflow outcomes, and end-to-end P95/P99. |

   Instrument candidate queries, bucket and pair rejection, category and terrain lookups, clear-path hits, and scalar propagation stages. Record stage timings and how many pairs each stage removes. Compare optimizations with identical workload and capacity settings.

3. Report the reference sound propagation target separately from measured numbers. The target is **0.2 ms average and 0.4 ms peak worker core-time**, with **zero rays in the common case**. Treat the standalone benchmark as a kernel and batch baseline. Establish budget compliance later from the live perception workload, including candidate-query and dispatch overhead. [Hearing propagation budget](Reference/02-perception/hearing-propagation.md#budgets)
4. Add the narrow Unreal module bootstrap and private automation dependency if shipping this standalone slice through the plugin. Build the portable target first, then verify UE registration and a separately linked `NexusAITests` consumer. Group scoped automation under `NexusAI.Hearing`. Use opt-in, compile-guarded Insights scopes if profiling is needed. Keep UE instrumentation out of the default portable measurement.

**Gate** Field-wise parity against the independent model, deterministic partition results, verified finite capacities, and published reproducible benchmark data. UE modular linking and scoped automation pass when module registration is included.

### Optimization experiments after profiling

- **SIMD range filter.** Prototype only if the scalar squared-distance filter is a measured hotspot. Evaluate listeners in packed coordinate arrays and preserve scalar classification at the exact range boundary and for the final partial batch. Include coordinate packing, dispatch, and result compaction in end-to-end timing. Keep a portable scalar path.
- **`log10` lookup table.** Prototype only if the spreading-loss calculation is a measured hotspot. Specify the distance domain, interpolation, and maximum dB error. Keep scalar evaluation as the reference and use it at the domain edges and near the hearing threshold when the approximation could change audibility.
- **Promotion gate.** Compare against the scalar baseline on plains, ridges, and dense crowds. Report end-to-end latency and worker core time alongside range and audibility parity. Adopt a variant only after repeatable improvement and acceptable boundary behavior.

## 3. Follow-on integration

| Order | Work | Prerequisite |
| --- | --- | --- |
| A | Wire a live perception adapter and a generation-safe arrival queue. Feed candidates from the AI spatial index and sample streamed horizon data. Measure the live intake and worker budgets. | Standalone propagation, fixture parity, and explicit truth-isolation allowlisting |
| B | Compute ambient floors from start/stop controls, weather, listener history, own actions, equipment, and later threshold shifts. Apply arrival-ordered updates and expose masked/drop counters. | Live adapter and stateless reception |
| C | Add localization and classification error, then attention, salience-limited inboxes, and reflex and cognitive delay paths. Publish uncertain percepts to beliefs. | Listener audibility and arrival timing |
| D | Implement indoor and mixed-space acoustics, including portal traversal, material loss, and missing-portal data policies. | Cooked room/portal data and door-state snapshots |

[Continuous stimuli](Reference/02-perception/stimulus-bus.md#continuous-sources) · [Sound localization](Reference/02-perception/sound-localization-error.md#purpose) · [Indoor propagation](Reference/02-perception/hearing-propagation.md#indoors-portal-graph)

## 4. Decisions to settle before the live adapter

- Confirm the authoritative sound-category data owner, Mid-band absorption, terrain loss defaults, sensitivity conventions, and how emitter strengths are authored.
- Confirm terrain elevation reference height and provisional tile policy with terrain owners. Set hearing grid resolution by area and benchmark 100 m cells on plains before setting a map default. Validate the sector direction, height convention, and finite horizon sampling range against sample tiles. A max-elevation sector approximates occlusion and can represent terrain that lies beyond the sound source. Compare against source-specific terrain samples before relying on it for near obstructions or long-range pairs.
- Confirm whether listener pose should be sampled at propagation time or predicted at arrival. The standalone path uses the supplied frozen pose. Confirm the proposed arrival-time floor sampling with the perception service.
- Choose integration caps from representative event and listener traces. The bus event cap bounds inputs, while listener fan-out separately bounds hearing pairs, scheduled arrivals, and work per frame.
- Preserve the truth boundary after the heard-candidate stage. The later localization layer publishes uncertain percepts for beliefs. Debug data remains scoped to perception diagnostics. [Truth and permitted consumers](Reference/03-memory-beliefs/truth-leak-guards.md#data)
