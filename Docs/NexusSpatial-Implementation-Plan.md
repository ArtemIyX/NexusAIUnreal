# NexusSpatial implementation plan

**Status** Proposed for `AI-15`. Roadmap item 20 delivers per-tile tactical data and TQS v1 for cover and firing-position queries. The wider M4 exit adds terrain analysis, path-cost profiles, overwatch queries in procedural tiles, and a TQS editor preview. [Build order](Reference/20-roadmap/build-order.md#ordered-list-first-20-work-items) · [Milestones](Reference/20-roadmap/milestones.md#milestones)

**Goal** Given a tile snapshot and a query context, generate stable cover data and return ranked cover or firing-position candidates through bounded, deterministic queries. Prove the same portable core headlessly with fake providers and in a streamed Unreal world through the two companion plugins.

The reference describes two runtime pipelines. The checkpoints below turn their stages into an implementation order.

## Dependency boundary

- **`NexusSpatial`** builds from one portable C++20 core in both standalone CMake and Unreal Build Tool. It owns tactical data generation, TQS, its data contracts, and the collision and navigation interfaces. The standalone build requires no Unreal or Box3D headers or libraries. Public data contracts use portable C++ and core-owned data. In Unreal builds the shared RuntimeSupport diagnostics use Unreal’s check macros.
- **`NexusPhysicsQueryUnreal`** implements `IPhysicsQuery` with Unreal world collision and batched traces. It handles physics-thread handoff, unit conversion, and mapping engine hit and material data to portable results.
- **`NexusNavQueryUnreal`** implements `INavQuery` with Unreal's navigation system. It handles tile or polygon access, projection, reachability, and path costs. Each provider depends on Unreal and the portable interface contracts independently.
- **`NexusAI`** assembles the providers, translates world streaming and agent context into portable inputs, and drives the core. `NexusAIEditor` owns Unreal asset authoring, cooker integration, and viewport preview. `NexusAITests` owns integration automation. A separate `NexusSpatialUnreal` plugin would be useful only if multiple Unreal projects need to reuse that integration. Other hosts can supply their own providers and wiring.
- Host engine data stays behind the adapters. The core works with bounded inputs and immutable snapshots or explicit request and result contracts. Portable tests exercise the core through fake providers and run on machines without an Unreal installation.

## Unreal plugin placement

Install the two companions as sibling project plugins alongside `NexusAI` under `NexusAIExample/Plugins/`. Each companion has its own `.uplugin` descriptor. Unreal 5.7 stops its normal plugin scan below a directory where it has already found a plugin descriptor, so nesting the companions under `Plugins/NexusAI/` will leave them undiscovered by that scan. Register `NexusSpatial` as a `Runtime` module in the existing `NexusAI.uplugin`. The standalone CMake target requires no plugin descriptor. [Unreal Engine 5.7 plugin folders](https://dev.epicgames.com/documentation/en-us/unreal-engine/plugins-in-unreal-engine?application_version=5.7#plugin-folders)

### Module registration and diagnostics

- Add `NexusSpatial.Build.cs` and a small Unreal-only translation unit that registers the module with `IMPLEMENT_MODULE`. Exclude that translation unit from CMake and keep Unreal `Core` private in the module build rules.
- Use `NEXUSSPATIAL_API` on entry points shared across Unreal modules. UBT supplies the macro in Unreal builds. The standalone build defines it as empty for static linking or uses standalone symbol visibility for a shared library. [Unreal module API specifiers](https://dev.epicgames.com/documentation/en-us/unreal-engine/module-api-specifiers-in-unreal-engine?application_version=5.7)
- Use build-selected diagnostics. Private engine builds can map invariant checks to `checkf` and opt-in scopes to Unreal Insights. Compile detailed scopes out of Shipping and standalone builds. Use portable assertions in standalone builds. Required validation and recovery run in every configuration and return explicit statuses for missing providers, bad inputs, and stale revisions.
- Keep provider plugins independent and avoid circular plugin dependencies. If they import the registered `NexusSpatial` module from `NexusAI`, the project enables them and the host receives their implementations through registration or injection. Keep concrete provider module dependencies out of `NexusAI` in that arrangement.

## Pipeline stages from the reference

### Per-tile tactical data

- [ ] Collect walkable navmesh boundary edges adjacent to obstacles. Exclude drop-offs.
- [ ] Sample and offset candidate positions along those edges.
- [ ] Classify cover height with short collision probes.
- [ ] Classify the protected directions with a directional ray fan.
- [ ] Classify left, right, and over-cover peeks.
- [ ] Read surface material or protection information from the collision adapter.
- [ ] Merge nearby candidates with similar normals using a deterministic tie break.
- [ ] Add corners from peek flags. Add door, window, and vantage markers when portal and terrain sources are available.
- [ ] Build spatial and body-to-point indices, then publish the tile snapshot.

[Tactical data generation pipeline](Reference/06-spatial-reasoning/tactical-data-generation.md#runtime)

### Tactical Query System

- [ ] Submit a request and resolve context from the agent snapshot, Blackboard, or beliefs.
- [ ] Generate a bounded set of candidates.
- [ ] Apply cheap filters and scores.
- [ ] Run a bounded navigation search per context and use the results for navigation tests.
- [ ] Prune candidates whose remaining score bounds cannot reach the top K.
- [ ] Batch ray tests for the remaining top K.
- [ ] Select and publish ranked results through the request ticket.

[TQS pipeline](Reference/06-spatial-reasoning/tqs/tqs-overview.md#pipeline) · [Service batching and cache](Reference/06-spatial-reasoning/tqs/service-batching-cache.md#runtime)

## Implementation checkpoints

### 0. Verify contracts and freeze scope

- [ ] Confirm which production APIs expose streamed tile IDs, collision geometry or material facts, and navmesh polygon or boundary data. Record the owner and thread rules for each.
- [ ] Audit the reference contracts `INavQuery`, `IPhysicsQuery`, and the ticket service against current code. Reuse implementations that meet the contract. The existing [Recast adapter](../Source/NexusAI/Public/Perception/Beliefs/RecastBeliefNavigation.h) and [vision ray port](../Source/NexusVision/Public/Vision/VisionRayPort.h) provide concrete precedents. Verify their capabilities before depending on them.
- [ ] Define two independently replaceable, core-owned interfaces for tile generation. The collision provider supplies stable obstacle identity, surfaces, batched probes, and material facts. The navigation provider supplies walkable boundaries, projection, and bounded reachability. If Unreal cannot export raw geometry through a supported API, its companion adapter can use navmesh boundaries with batched collision probes.
- [ ] Define units, tile identity and revision identity, stable output ordering, request and result limits, cancellation ownership, and explicit missing-provider and missing-data outcomes.
- [ ] Set the first acceptance scenario. Use a single procedural or synthetic tile with a wall, a drop-off, and an unreachable region. Add cover and firing-position golden fixtures before expanding scope.

**Exit gate** A standalone CMake target builds and runs a fixture with fake providers without an Unreal SDK, headers, libraries, or build tools. An independent Unreal build loads the registered `NexusSpatial` runtime module and links a public API call from another module.

#### Checkpoint 0 contract decisions

- The [query contracts](../Source/NexusSpatial/Public/Spatial) use finite double-precision metre positions and opaque nonzero world/tile identities. A host supplies distinct tile, navigation and collision revisions. A result for the old tuple cannot stand in for the replacement. Polygon IDs belong to one nav revision. Portable outward-facing geometry is copied and directed boundary edges keep walkable space to the left when viewed from above.
- [Navigation](../Source/NexusSpatial/Public/Spatial/INavQuery.h) returns an owned immutable boundary lease, projected locations by value, and one bounded search result per supplied destination in input order. A successful empty boundary snapshot represents a loaded tile. Reject boundary edges with no XY extent and validate every destination before search. One search is capped at up to 2,048 discovered nodes, including its frontier. Exhaustion leaves all results untouched and reports `SearchBudgetExhausted`. The host serializes calls on the provider's owning thread. A companion may expose a prepared worker-safe implementation when it has copied its engine data. Recast's tile references and polygon vertices, edges, wall segments and neighbours are the Unreal access points. The companion must use the navigation batch query lock and copy its results before publishing.
- [Physics](../Source/NexusSpatial/Public/Spatial/IPhysicsQuery.h) accepts a borrowed batch and copies it before accepting a ticket. It returns one row per ray, including misses, and copies stable obstacle and optional material identities into portable results. The host serializes calls on the provider's owning thread. In the Unreal companion, trace submission and completion pumping run on the game thread. UE's previous-frame trace access window requires pumping every frame and retaining unread portable results.
- Each provider owns its slots. A ticket identifies a slot and generation. Cancellation is idempotent and keeps the slot and referenced work alive until terminal poll. Stale generations cannot address a recycled slot. Statuses distinguish unavailable data, stale revision, capacity, allocation failure and terminal outcomes. Non-successful requests preserve caller buffers. [Limits](../Source/NexusSpatial/Public/Spatial/SpatialLimits.h) cap a navigation snapshot at 4,096 boundaries and 256 KiB of boundary payload, plus 256 rays or destination checks per batch and 64 outstanding physics slots per provider.
- The [standalone fixture](../Tests/Standalone/Spatial/SpatialProviderTest.cpp) exercises a wall, a drop-off and a disconnected polygon through independent fake providers. It checks ordered owned boundaries, projection and reachability, retained leases, copied requests, short output, cancel/drain, and stale tickets. The Unreal smoke test links the exported snapshot function from `NexusAITests`. Tactical classification and query ranking are acceptance gates for later checkpoints.

### 1. Generate deterministic cover in the portable module

- [ ] Add bounded input, output, and scratch storage. Check counts and byte limits before allocation.
- [ ] Implement edge filtering, sampling, walkable projection, and clearance checks.
- [ ] Feed geometry and batched probe results into height, direction mask, peek, and protection classification. Treat missing material information conservatively.
- [ ] Merge duplicate points with a stable tie break. Assign stable IDs and build spatial and obstacle-to-point indices.
- [ ] Add golden tests for exact output and boundary tests for drop-offs, unwalkable points, missing inputs, capacity exhaustion, and shuffled input ordering.
- [ ] Inject allocation and processing failures. Verify that candidate data is discarded and the caller's previous result stays valid.

**Exit gate** Identical inputs produce byte-identical cover output in portable Debug and Release. The prepared processing interval makes zero measured allocations.

The [single-tile generator](../Source/NexusSpatial/Public/Spatial/SpatialCoverGenerator.h) prepares one replacement tile before starting the job. Default spacing is 0.75 m, stand-off is 0.35 m and duplicate distance is 0.35 m. Obstacle and unclassified edges need real primary-wall hits. Known drop-offs are skipped. Samples whose projection crosses the edge or exceeds the projection radius are discarded. Candidates get body clearance, height, separate 16-direction fans for crouched and standing posture, and lateral/over-cover peek probes. The selected posture's fan only counts hits from the primary obstacle. Lateral peeks require a projected destination in the same convex walkable polygon, clear low and crouched movement rays, and a clear sight probe. Each candidate uses 47 rays, with up to five complete candidates per physics batch. Mixed or unknown material receives zero ballistic protection. At most 128 attempted samples are processed, and any budget rejection leaves the previous tile active. Near-normal duplicates favor more covered directions, then the earliest stable edge/sample key.

The [published tile](../Source/NexusSpatial/Public/Spatial/SpatialCoverTile.h) owns its points, canonical bytes and sorted obstacle and planar cell lookups. The owner calls Advance until a terminal status, including after cancellation or revision retirement. Physics results cannot publish when their revision is stale. Portal, corner records and terrain-vantage markers are deferred.

### 2. Implement the two Unreal providers and wire tile lifecycle

The provider plugins and portable TQS work can proceed in parallel once the contracts are stable. The standalone library can ship independently.

- [ ] Implement `IPhysicsQuery` in `NexusPhysicsQueryUnreal` and `INavQuery` in `NexusNavQueryUnreal`. Build each independently. Gather engine data on the permitted threads, convert units at the adapter boundary, and copy bounded snapshots before starting worker work.
- [ ] Verify Unreal discovers both sibling plugin descriptors. Confirm the dependency graph is acyclic, enable both provider plugins via the project, and wire their implementations into the existing `NexusAI` host. Route tile lifecycle notifications through the host.
- [ ] Start generation when collision and navigation for the tile are ready. Batch collision requests through the appropriate engine-owned phase and process results at a defined stage boundary.
- [ ] Publish an immutable candidate revision only after successful validation. Preserve the active revision on failed regeneration and keep older revisions alive for in-flight readers.
- [ ] Handle tile unload, obstacle destruction, and nav revision changes. Cancel or drain old work and reject late results whose tile revision has been retired.
- [ ] Test tile-ready ordering, partial provider readiness, unload during generation, invalidation, and failed rebuild through Unreal automation.

The [world host](../Source/NexusAI/Public/Spatial/NexusSpatialWorldSubsystem.h) uses explicit tile registration, revision submission and retirement. Game worlds assemble one factory per provider role from the modular feature registry. Missing roles return `Unavailable`; ambiguous roles return `Failed`. The host supports 16 registered or draining tiles and admits up to two rebuilds per world tick in ascending slot order from a rotating cursor. Request arrival order does not affect that order. Physics pumps every active world tick, independently of admission. A full physics provider defers submission while keeping the job and previous output. Provider registration changes fence new calls and defer retirement until a synchronous provider call returns. Failed rebuilds preserve the prior active lease, and generation-tagged handles cannot observe a reused slot. Factory removal and world teardown cancel jobs, detach native work and consume terminal acknowledgments before the providers are released. Acquired cover leases own their data across replacement and teardown.

The Recast companion uses the salted native `FNavTileRef` as the tile key in one world/navmesh instance. The streamer explicitly registers a replacement key after native tile reload. The producer allocates world-monotonic tile generations, including across default mesh replacements that can reuse raw native refs. Replacing the default Recast actor or its Detour mesh clears the adapter's revision stamps. The next tile generation must exceed every generation accepted on the previous mesh. Within a tile lifetime, increase the navigation revision when navigation geometry or its default filter changes and the collision revision when collision facts change. A provider holds up to 64 acquired revision stamps, reclaims stamps for unloaded native tiles and returns capacity if all records remain live. Old copied geometry survives unload. Read access is game-thread serialized under the Recast batch query lock. Boundaries, projection and graph traversal honor the same default Recast flags and area exclusions. The native adapters check finite metre coordinates and stock centimetre world bounds before converting them to Unreal vectors. Public Detour metadata preflights tile polygon and link counts before the engine's `TArray` gathers. The adapter rejects more than 4,096 ground polygons in a tile, an engine wall-segment result reaching its 64-row cap, or a reachability expansion with more than 256 native links. Recast allocation remains engine-owned. Reachability uses one deterministic ground-polygon search with at most 2,048 discovered nodes, metre costs between polygon centres and endpoints, and no off-mesh jumps or area multipliers in this slice.

The collision companion prepares eight 256-ray ticket slots and 64 active tile revision records per provider world. The host announces a revision before accepting a rebuild and retires it before releasing the tile handle. Packets must match the announced portable world and exact tile revision. The companion copies submissions, dispatches UE visibility traces during world ticks and copies complete hit/miss rows in the next-frame read window. A dropped native result fails the packet without publishing output. Superseded or retired packets preserve caller output and report stale, after native drain if already dispatched. A retired lifetime cannot be reannounced while any of its tickets remain unacknowledged. A higher tile generation can proceed while those tickets drain. Explicit cancellation detaches callback-free native work and holds the portable ticket until acknowledgement. Obstacle IDs derive from the component path relative to the owning world plus native item ID. They are scoped to that world and collision revision. Physical material IDs are Unreal surface indices plus one, with zero for missing material. UE owns trace buffers, component names and collision query allocations.

**Exit gate** A streamed tile publishes cover, and tile reuse or invalidation cannot publish stale results. Run `Automation RunTests NexusAI.Spatial.Native` with both sibling plugins enabled and `-NexusSpatialRequireNative` to fail on missing factories. The native fixture builds transient collision and Recast data, drives normal game-world ticks and removes and rebuilds an actual Recast tile. The core-only host also runs the fake-provider lifecycle fixture with companions disabled.

### 3. Implement bounded TQS v1

- [ ] Add request, query definition, ticket, and result contracts. Resolve contexts through sanctioned snapshots or fixtures.
- [ ] Implement `CoverPoints` and the navigation-based fallback. Keep candidate caps and stable candidate order.
- [ ] Run cheap hard filters and normalized scores, then one bounded navigation search per shared context. Prune with an admissible score bound and batch the ray stage for top K.
- [ ] Implement `FindCover` and `FindFiringPosition` using the reference queries. Include a deterministic best-result mode and stable ties. Compare pruned results against a reference evaluator on small fixtures.
- [ ] Schedule work with explicit per-tick budgets and deterministic deferral. Exercise cancellation at each stage, empty results, missing tile data, nav/ray-provider failures, and deterministic replay.

The [single-query job](../Source/NexusSpatial/Public/Spatial/SpatialQueryJob.h) copies the definition and up to 128 caller-supplied exclusion keys and holds exact-revision leases. Cover is sourced from the immutable tile. With no tactical lease, an opted-in query with an acquired navigation lease projects 16 samples at alternating fractions of the query radius. A loaded empty tactical tile publishes an empty result. The job admits up to 128 candidates and 16 ranked positions. The radius is bounded at 100 m, the path budget at 10,000 m, and one navigation search checks all surviving destinations using at most 2,048 discovered nodes.

Ranking uses normalized nonnegative weights for directional cover, protection, proximity, path cost and firing pose. A direct directional mask match contributes 1.0, an immediate adjacent lane contributes 0.5, and other directions contribute zero. The 16 lanes wrap around. Each candidate's cheap/navigation score plus its possible ray contribution supplies an admissible upper bound. Ties use source and edge/sample identity. `TopK` limits each packet to at most 16 candidates and each candidate to at most nine rays. Total dispatch is capped at 1,024 rays. If the total cap leaves a candidate able to change the result, the job reports `RayBudgetExhausted` and preserves the previous result. Prepared packets retain their geometry and outcomes across provider backpressure and small dispatch slices. Any positive per-step quota can submit the next ray when the provider has capacity. Zero quota still polls and drains retained tickets. The owner keeps the job and both ports alive through terminal drain.

Baked lateral firing poses must reproject onto the base polygon, clear horizontal rays at two heights, and have a clear target line. Over-peeks require vertical clearance. Ring firing requires five vertical body-clearance lines and a clear upright sight line. A positive minimum coverage requires actual crouched shelter. A positive coverage weight also measures crouched shelter when the minimum is zero and adds weight only when the probe confirms shelter. These discrete samples approximate clearance. The query accepts one supplied target and optional target-obstacle identity, plus reserved/invalid cover keys from the caller. Multi-threat scoring and capsule sweeps are separate work.

The [portable service](../Source/NexusSpatial/Public/Spatial/SpatialQueryService.h) prepares 16 reusable query slots, 16 current tile records and 16 native ray groups before admitting work. A terminal result holds its slot until polled. Higher priority admits first, followed by requester and sequence in ascending order. Each tick separately limits new admissions, navigation searches and accepted native rays, with up to 256 dispatched rays. Candidate and pose projections remain within the single-query caps. Zero quotas still poll and drain. The owner pumps the underlying physics port and keeps its revision state synchronized.

Navigation groups match the complete origin position and polygon, revision, path-cost limit and node cap. They search the exact union of position-and-polygon destinations, up to 256, and split results back into member order. Members that would overflow the union are deferred. If a shared search exhausts its node cap or rejects a destination, its members retry individually on later ticks. The service grants each member its ray quota in admission order before grouping. Physics groups share only an exact revision and retain member offsets and progress across partial dispatch and provider backpressure. Public tickets belong to their issuing service instance. Acknowledging a drained public slot resets its private ray ticket counter while advancing the public generation on reuse. Cancelling one member leaves the native group running for its peers. The service cancels the group when every member retires and waits for terminal native acknowledgement. Tests check these invariants and warmed zero allocation in portable mode.

The [Unreal world subsystem](../Source/NexusAI/Public/Spatial/NexusSpatialWorldSubsystem.h) prepares the query service on first use and ticks it on the game thread after the underlying physics pump. Each world tick admits up to four queries, performs up to two shared query navigation searches and submits up to 64 query rays. Cover generation has its own admission and ray work. The runtime entry point takes caller-supplied metre observations and bounded exclusions. It rejects invalid, duplicate or full submissions before native work. Accepted ingress can acquire one exact navigation snapshot and project the origin synchronously. These ingress calls are separate from tick quotas. It uses matching cover, including a loaded empty tile. An older cover lease remains valid for existing readers. New requests require matching tactical data or an opted-in fallback with an exact navigation lease. Tile handles carry the issuing world subsystem's identity. Query tickets also carry a monotonic service generation that fences old tickets after optional provider replacement. Query revision preflight can reject a replacement before the native physics revision or the active request changes.

**Core exit gate** A headless scenario returns expected rankings for both v1 queries. In the native `NexusAI.Spatial.Native.StreamedQueries` fixture, a real Recast low wall supplies compatible cover and firing requests that share a navigation search. Native visibility confirms crouched cover and an elevated firing pose. Collision revision advance and cancellation preserve caller output. The fake world fixture exercises lazy allocation failure and drains old native work when replacing a provider.

[Query catalogue](Reference/06-spatial-reasoning/tqs/query-catalogue.md#combat-individual) · [TQS tests](Reference/06-spatial-reasoning/tqs/tests.md)

### 4. Authoring, preview, and verification

- [ ] Add a minimal query authoring and cook path. Validate contexts, bounds, and cost order. Use the same cooked evaluator for editor preview and play.
- [ ] Expose stage counts, rejected candidates and reasons, scores, selected points, and the tile revision in debug output. Add a viewport preview for cover and firing-position queries.
- [ ] Run standalone CMake Debug and Release without Unreal installed or on the build path. For the Unreal integrations, build Development Editor and Win64 Shipping and run the new Unreal suites plus affected scheduler, world lifecycle, and decision suites.
- [ ] Capture guarded Insights scopes for tile generation, invalidation, query stages, and whole update. Record workload, trace settings, worker core-time, phase and whole-update percentiles, memory, allocations, budgets, and deferral counts.
- [ ] Compare the measured workload to the draft reference targets. Examples are 15 ms worker core-time per tile, 1 ms core-time per invalidation, and bounded candidate and ray counts. Treat machine-dependent timing as measured evidence and keep automation assertions independent of frame rate.

The [cooked query lease](../Source/NexusSpatial/Public/Spatial/SpatialCookedQuery.h) owns the validated runtime definition, a content revision and the canonical 92-byte v1 payload. The wire encodes each field in little-endian order, converts negative zero to positive zero and rejects noncanonical input before allocation. The [native data asset](../Source/NexusAI/Public/Spatial/NexusSpatialQuery.h) exposes editor-only authoring and stores the native payload in a versioned archive envelope. Failed edits or loads keep its prior active lease. Legacy package loads bound both envelope and payload reads to the matching export. A rejected native tail advances only to that trusted export end before setting the archive error. Cooked export archives require the native payload to consume the exact bounded remainder. Previously acquired revisions survive edits and object lifetime.

`NexusAI.Spatial.Authoring.Asset` exercises object archive round trips and failure paths. `NexusAI.Spatial.Authoring.Package` saves and reloads a real package. In a scratch project, add `-WriteNexusSpatialVerification` to that automation run to write `/Game/NexusSpatialVerification/FindCover.FindCover` for the Windows cook gate. Its expected content revision is `5041291738282797250` and the test logs the exact payload.

Place a [Nexus Spatial Query Preview](../Source/NexusAIEditor/Public/Spatial/NexusSpatialQueryPreview.h) marker in an Editor world with both companion plugins enabled and Recast navigation available. Assign a query asset, set the marker and its local target offset, then use **Run Preview**. The marker takes an immutable cook of the current authoring values without installing them in the asset. It acquires an Editor-only tile holder and uses the same query service as play. Up to 32 marker holders share immutable tile builds. Immediate rerun can reacquire a tile before deferred retirement, and a pending retirement defers retries for up to 120 viewport ticks. Component removal, end play and destruction release the holder and queue cancellation. The world host retires the tile after its final holder and acknowledges terminal tickets. A run revalidates the Recast instance and salted tile before submission and publication. There is no automatic collision-only edit feed. To include a collision edit, end previews on that tile, allow it to retire, and run again.

The selected marker draws candidate and firing pose positions, optional traced segments and up to eight labels for selected scores and distinct rejection or pruning reasons. Diagnostics retain up to 128 candidate rows and 128 evaluated rays, including blocker identity and position. Returned rays that cannot be recorded, including an unused partial packet suffix, count as omitted. The result also carries the tile and cooked definition revisions, stage counts and omitted-ray count. Diagnostic storage is opt-in. Command-line automation `NexusAI.Spatial.Native.EditorPreview` runs the marker in an isolated Editor world and compares its result with a runtime submission through the same provider pair.

For the [native performance fixture](../Source/NexusAITests/Private/Spatial/SpatialNativePerformanceTest.cpp), build Development Editor with `NEXUSSPATIAL_INSIGHTS=1` and both companion plugins. Run the same executable twice with `-NexusSpatialMeasure -NexusSpatialRequireNative -ExecCmds="Automation RunTests NexusAI.Spatial.Native.Performance"`. Use `-notrace` for one run and `-trace=cpu,frame,bookmark,counters -tracefile=<absolute-path>.utrace` for the other. The default build omits the private trace scopes, as do Shipping and standalone builds.

After warming the two query kinds, automation issues 32 collision revisions on the same native wall tile, 256 cover and firing pairs at four pairs per burst, four nearby tile requests together, and one in-flight wall tile retirement. The fixture steps a real game world with a fixed simulation increment. Its `NEXUS_SPATIAL_PERF` rows separate elapsed time and world-step counts from summed game-thread cover Prepare, Begin and Advance calls, Spatial host update and outer world tick. The retirement API call and time to reopen the drained slot are separate. Request-to-observation timings include the fixture's consecutive world steps and bookkeeping. They do not measure display-frame latency, worker CPU or core-time. Individual cover Advance scopes are processing slices, so their percentiles do not represent total tile cost.

The native rows count candidates, results, published cover points and canonical bytes, nav sharing and deferrals, ray batches and drain, and ticks with an admission backlog. The world admits two cover builds per tick and up to four tactical queries, two query nav searches, and 64 query rays per tick. Cover probes use their own budget. Allocation attempts cover only the game thread's RuntimeSupport allocator during the sampled tick and request boundaries. They exclude engine allocations, callback-free native trace workers and other threads. Cooked bytes count the published payload, not resident memory. Warmed query allocations are asserted at the measured boundary. The standalone allocator probes cover separate prepared core paths. The current game-thread pipeline and Unreal trace backend do not provide comparable worker core-time measurements for the draft 15 ms per tile and 1 ms localized invalidation targets.

#### Native measurement results

Six captures used UE 5.7.4 Win64 Development Editor with NullRHI on Windows 11 Pro and an AMD Ryzen 9 9950X3D. Three matched pairs alternated trace order. All six passed with identical non-timing workload counters. Each cell below gives the range across runs for p50 / p95 / p99 in microseconds. Sample counts are per run.

| Measurement | Samples | Trace off | Trace on |
|---|---:|---|---|
| Cover Prepare + Begin + Advance, summed per rebuild | 32 | 41.4–47.8 / 53.4–54.6 / 55.2–62.0 | 42.8–47.8 / 53.4–56.4 / 53.7–90.5 |
| Cover request to publication observed | 32 | 701.9–750.2 / 892.6–1006.1 / 913.0–1154.7 | 716.1–750.6 / 939.1–1019.7 / 944.0–1068.5 |
| Cover phase Spatial host tick | 512 | 25.8–26.3 / 39.6–40.2 / 42.4–58.6 | 25.8–26.0 / 39.7–39.8 / 41.9–57.6 |
| Cover phase outer world tick | 512 | 46.2–47.1 / 69.1–81.5 / 98.7–136.1 | 46.1–46.6 / 75.1–82.6 / 108.5–116.9 |
| Query phase Spatial host tick | 256 | 4.0–4.2 / 4.6–8.5 / 7.3–11.1 | 4.0–4.1 / 5.0–6.6 / 10.9–11.9 |
| Query phase outer world tick | 256 | 12.1–17.6 / 22.0–31.6 / 31.2–73.5 | 12.2–12.6 / 23.6–27.3 / 58.1–71.0 |
| Query submission to result polled | 512 | 56.2–66.9 / 76.6–122.3 / 121.7–166.2 | 55.5–57.3 / 77.2–115.2 / 136.7–200.0 |

The 32 rebuilds stepped 16 times each and published a cumulative 224 points and 21,856 encoded bytes. The measured tick paths made 96 RuntimeSupport allocation attempts. The warmed queries returned 512 results from 3,584 generated candidates before filtering to the single destination. They recorded 128 shared nav searches over 128 destinations, 1,024 dispatched rays in 128 batches, 64 admission backlog ticks, zero navigation deferrals and zero RuntimeSupport attempts in sampled ticks and ingress. The four-tile burst completed in 17 steps, publishing 14 points and 1,486 encoded bytes with 12 RuntimeSupport tick allocation attempts. One in-flight retirement per run took 0.7–1.2 µs for the API call and 56.8–87.6 µs to reopen the drained slot with trace off. The trace-on observations were 0.7 µs and 66.9–89.1 µs.

The trace-on CPU exports recorded 809 game-thread world update scopes per capture across warm-up and all phases. Their p50 / p95 / p99 ranges were 21.1–21.7 / 39.8–39.9 / 69.7–74.5 µs. The corresponding physics pump ranges were 19.0–19.1 / 39.0–39.2 / 67.7–74.0 µs. The 37 cover index scopes measured 0.2 / 0.4–0.5 / 0.4–0.8 µs, and encoding measured 0.3 / 0.5–0.9 / 0.6–1.9 µs. Shared query navigation recorded 793 inclusive invocations, including idle calls, with p95 of 2.0–2.1 µs and p99 of 2.4–3.2 µs. These ranges are machine-specific observations. The captures did not expose worker timings under `AsyncTraceTask` or `Raycast` scope names, and no resident-memory capture was taken. The game-thread rebuild slices and retirement bookkeeping do not verify the draft worker or localized affected-cell targets.

Portable Debug and Release, standard Development Editor, and Win64 Shipping passed. The broad native regression reported 105 passing tests with nine fixture warnings and no crash markers. A Shipping build requested with Insights enabled still compiled both `NexusSpatial` and `NexusAI` with `NEXUSSPATIAL_INSIGHTS=0`. Scratch evidence uses the `checkpoint4c-final` capture prefix and `checkpoint4c-regression.log`.

**Exit gate** A designer can preview the two v1 queries using the same cooked runtime verified in automation. The report records timing and allocation boundaries. [TQS editor and preview](Reference/14-tools/editors/tqs-editor-and-preview.md) · [Performance budgets](Reference/16-performance/budgets.md)

### 5. Close the wider M4 milestone

- [ ] Add the terrain analysis inputs required by the first overwatch query, including the applicable height, crest, or viewshed signals.
- [ ] Integrate path-cost profiles through the navigation adapter and add an overwatch query against procedural tiles.
- [ ] Demonstrate cover, firing-position, and overwatch queries in procedural tiles with editor preview. Record golden outputs, diagnostics, and performance.

**Exit gate** The procedural-tile demonstration satisfies the M4 exit criteria. [Terrain analysis](Reference/06-spatial-reasoning/terrain-analysis.md) · [Path-cost profiles](Reference/06-spatial-reasoning/path-cost-profiles.md) · [Milestones](Reference/20-roadmap/milestones.md#milestones)
