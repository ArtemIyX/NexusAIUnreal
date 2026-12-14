# NexusSpatial FindOverwatch implementation plan

**Status** The single-tile FindOverwatch slice is implemented and verified on `AI-15` at `416c8e6`.

## First deliverable

Add a single-tile `FindOverwatch` query. The caller supplies an origin, the current tile revision, and 1–8 ordered observation samples in world metres. Each sample has an aim point and a positive weight. A route or sector is represented by samples chosen by the caller. The query returns ranked reachable positions with the ray-confirmed visible fraction, geometric path distance, weighted path cost, and optional diagnostics.

Use terrain crests and existing cover points as candidate sources. The first release handles static geometry through the current visibility provider and a single observation height. Track-driven scoring, tree-line extraction, separate foliage transmittance, continuous viewsheds, and squad positioning can follow when needed. The catalogue describes those broader capabilities. [TQS query catalogue](Reference/06-spatial-reasoning/tqs/query-catalogue.md#findoverwatch)

## 1. Add the request and revision contract

- Add a dedicated overwatch definition and observation context to the runtime query path. Keep the existing Cover and Firing Position validation and encoder intact. Use a typed runtime submission through the existing query service and world host so the new kind shares admission, cancellation, and result publication.
- Validate finite coordinates, 1–8 samples, finite positive weights, and a finite positive weight sum before accepting a ticket. Copy the ordered sample array before returning an accepted ticket and retain the exact-revision terrain, cover, nav and optional exposure leases used by the job. Keep query context out of the v1 cooked payload.
- Require an exact nav revision and a current terrain or cover source. Report `Unavailable` if neither candidate source exists, `StaleRevision` for a supplied or retired mismatched revision, and `Empty` if available inputs yield no qualified positions. Preserve caller output on invalid, stale, cancelled, or exhausted requests. Treat an explicitly supplied stale exposure raster as stale under the existing path-context rules.

## 2. Generate, project, and rank positions

- Scan the bounded terrain grid for applicable military-crest cells and read the tile's existing cover candidates. Use crest-facing bits toward at least one observation sample to prioritize terrain candidates. Skip holes and out-of-radius points. On flat or terrain-free tiles with current cover, use the cover source.
- Cap the combined shortlist at 64 candidates before projection or ray work. Order each source by squared distance to the origin and stable source key, then alternate terrain and cover candidates, starting with terrain, so a dense source cannot use the entire shortlist. Use row-major terrain indices and existing cover keys as identities. After projection, merge exact position-and-polygon duplicates with a stable source tie break.
- Use the existing batched reachability path. Default to Travel and accept a caller-supplied path profile through `FSpatialPathContext`. Reject unreachable positions even when visibility is high. Start with one navigation search for a compatible group. Different observation arrays can share navigation when their existing path context matches. Each query retains its own visibility score.
- Trace from a fixed, configurable eye-height offset above each projected position toward the observation samples. Compute visible fraction as visible sample weight divided by total sample weight. Rank first by descending visible fraction, then ascending weighted path cost, then stable source key. Return positions meeting the configured minimum visible fraction. Terrain facing helps choose candidates but contributes no visibility credit.
- Reserve storage before processing. The first slice permits at most 64 candidate projections, 64 destinations per job, and 512 visibility rays per job. Use the existing per-tick physics quota, packet splitting and cancellation drain. Evaluate the bounded shortlist before adding score pruning. A smaller requested budget that prevents a definitive result reports `RayBudgetExhausted` and preserves output.

## 3. Add preview and diagnostics

- Extend [Nexus Spatial Query Preview](../Source/NexusAIEditor/Public/Spatial/NexusSpatialQueryPreview.h) with an overwatch mode and editable marker-relative sample offsets and weights. Submit through the same world entry point as runtime. Show selected positions, eye points, clear and blocked sample rays, visible fraction, and path cost using bounded diagnostics.
- Define diagnostics for missing or stale input, projection failure, unreachable position, blocked sample, threshold rejection, and allowance exhaustion. Show the terrain, nav and exposure revisions used. Keep the current v1 asset selector for Cover and Firing Position. If reusable overwatch authoring is needed later, give it a versioned format with its own migration tests.

## Tests

| Layer | Selector or fixture | Required assertions |
|---|---|---|
| Portable scoring | `SpatialOverwatchTest` | With sample weights `1, 2, 1`, a ridge seeing the weight-2 and one weight-1 sample scores `0.75`. A nearer cover point seeing the two weight-1 samples scores `0.50`. The ridge wins if reachable. With the ridge disconnected, the cover point wins. At a `0.75` minimum, the ridge qualifies exactly. |
| Portable candidates | `SpatialOverwatchTest` | Flat or terrain-free mode uses current cover. Holes, out-of-radius positions, rejected projections, and duplicate projections behave as specified. A fixture with more than 64 inputs proves the cap and source fairness. Equal visibility prefers lower path cost. Equal visibility and cost produce identical ordered keys across replays and shuffled cover input. |
| Portable admission and work | `SpatialQueryServiceTest` | Reject invalid samples and stale leases with unchanged output. Mutate the caller sample buffer and release caller lease references after submit. The queued job uses its original inputs. Identical navigation contexts share one search despite different observation samples. Different profiles or exposure leases get separate searches. Exercise partial dispatch, budget exhaustion, revision retirement during rays, cancel-and-drain, injected preparation failure, and zero allocations after warm-up. |
| Compatibility | Existing `SpatialCookedQueryTest`, `SpatialQueryTest`, and `SpatialPathProfileTest` | Keep golden v1 payload bytes, Cover and Firing Position ordering, neutral Travel, and existing profile behavior. |
| Native runtime | `NexusAI.Spatial.Native.Overwatch` with `-NexusSpatialRequireNative` | Build a transient navigable ridge and a lower cover candidate. Place three synthetic observation points and a real occluder. Assert the visible fractions, stable winner, and native reachability. Move the occluder under a new collision revision and assert the new ranking and stale fencing for the old ticket. |
| Native preview | `NexusAI.Spatial.Native.OverwatchPreview` with `-NexusSpatialRequireNative` | Preview and runtime return the same candidate keys, ranks, visibility and path metrics for the same revision and samples. Verify diagnostics show at least one clear and one blocked sample. Cancel or remove the marker and verify the ticket drains and its tile lease is released. |

## Exit gates

- Pass standalone Debug, Release, and AddressSanitizer, then UE Development Editor and Win64 Shipping. Run the focused native selectors and the broader headless `NexusAI` regression. Require the native fixtures to execute and scan logs for assertions, ensures, and crashes.
- Record deterministic portable golden rows and native winners with numeric tolerances. Record the workload, trace settings, candidate count, navigation batches, submitted rays, and generation, navigation, ray, and whole-query timings. Compare against the existing service caps and report any deferred work.
- For the wider M4 sign-off, demonstrate Cover, Firing Position, and Overwatch in the same procedural-tile scenario using the editor preview. Record the expected winner, diagnostics, and performance for each query. [M4 implementation checkpoint](NexusSpatial-Implementation-Plan.md#5-close-the-wider-m4-milestone)

## Implemented behavior

Supply an [overwatch definition and observation context](../Source/NexusSpatial/Public/Spatial/SpatialOverwatchRequest.h) in the existing query request. The world host resolves the origin and pins current terrain or cover, exact navigation, and any supplied exact exposure raster. The service copies the ordered samples before returning an accepted ticket. Runtime and preview use the same path context, ticket lifecycle, and result publication. Overwatch authoring lives in the runtime request and preview marker fields. Query assets retain the 92-byte v1 Cover and Firing Position payload.

Military crests with a facing lane towards an observation sample enter the terrain shortlist first. Within each facing group and in the cover shortlist, squared distance and source key determine order. The combined shortlist alternates terrain and cover, starting with terrain. Exact projected position and polygon duplicates keep terrain ahead of cover, then the lower key within the source. An available terrain grid with no suitable crest still permits current cover candidates.

Reachable candidates share the existing navigation search and ray quotas. The job evaluates the bounded shortlist and ranks visible fraction descending, weighted path cost ascending, then stable key. An observation at the eye counts as visible without a trace. Diagnostic rows mark coincident sample indices, and ray records keep their original sample indices. Results carry nav, terrain, and exposure revisions when used. Per-candidate and ray records show rejected projections, unreachable positions, threshold rejection, and blockers. Missing input, stale input, and exhausted allowance return their specific status and preserve caller output.

## Verification evidence

### Portable fixtures

| Scenario | Ordered result and work |
|---|---|
| Weights `1, 2, 1` | `TerrainCrest 0/2` at 0.75, then `Cover 9/0` at 0.50. Both are reachable. Travel cost equals the ridge distance, which exceeds the cover distance. Two projections and six rays. |
| Minimum visible fraction 0.75 | Only `TerrainCrest 0/2` qualifies, at exactly 0.75. |
| Disconnected ridge | Only `Cover 9/0` qualifies, at 0.50. Three rays. |
| Coincident observation | The mixed case returns 0.75 with two traced rays. The all-coincident case returns 1.00 with zero submitted rays, packets, and ray-evaluated rows at zero dispatch quota. |

The shortlist stress case reaches 64 projections and 512 rays. Service fixtures exercise one-ray dispatch slices, compatible nav sharing across different observation arrays, separate searches for different profiles or exposure leases, copied caller inputs, retirement and cancellation drain, allocation failure, and zero allocations after preparation. Golden v1 bytes and existing query and path-profile results pass in the same suites.

### Native runtime and preview

`NexusAI.Spatial.Native.Overwatch` uses live Recast and visibility on one transient procedural tile. The ridge key `2/0/2` wins with 0.75 visibility at 5.131 m Travel distance and cost. The cover key `0/9/1` scores 0.50 from the query origin, at 0 m distance and cost. Moving the occluder under a new collision revision reverses the order and visibility fractions. The old ticket returns stale with caller output preserved. Each pass has two candidates, one navigation batch, and six rays. The assertions use a 1e-9 tolerance for visibility and Travel cost parity. Recorded distances below are rounded observations, with distance equal to cost for the winning Travel rows.

| Runtime pass | Winner | Visible fraction | Distance / cost (m) | Whole query, trace off (ms) |
|---|---|---:|---:|---:|
| Unoccluded calibration | `0/9/1` | 1.000 | 0.000 / 0.000 | 0.168 |
| Ridge wins | `2/0/2` | 0.750 | 5.131 / 5.131 | 0.079 |
| Cover wins after collision revision | `0/9/1` | 0.750 | 0.000 / 0.000 | 0.045 |

`NexusAI.Spatial.Native.OverwatchPreview` runs all three modes through the preview marker on the same procedural editor tile and revision. It compares Overwatch keys, order, visibility, eye positions, and path metrics against direct runtime submission. It verifies clear and blocked sample rays, identifies below-threshold candidates, and destroys a marker with visibility work in flight to verify cancellation drain and tile release.

| Preview mode | Winner | Score or visibility | Path cost | Candidates / nav batches / rays | Whole preview, trace off |
|---|---|---:|---:|---:|---:|
| Cover | `0/9/1` | 0.760 score | 0.302 | 6 / 1 / 5 | 33.542 ms / 4 ticks |
| Firing Position | `0/9/1` | 0.758 score | 0.302 | 6 / 1 / 9 | 33.057 ms / 4 ticks |
| Overwatch | `0/9/1` | 0.750 visible | 0.081 | 8 / 1 / 24 | 66.835 ms / 8 ticks |

### Timings and gates

Trace-off native timings measure submit through terminal poll. Preview timings include viewport ticks and are elapsed latency. All focused workloads fit within the 64-projection, 64-destination, 512-ray job limits. The host retains its per-tick budgets of four admissions, two navigation searches, and 64 rays.

A separate isolated headless runtime capture used NullRHI, `NEXUSSPATIAL_INSIGHTS=1`, and the `cpu,frame,bookmark,counters` trace channels. Game-thread timing events in `verified-overwatch-stage-events.csv` include the in-flight retired run. Scope times are inclusive. Ray scopes measure job work on the game thread, while native worker trace time lies outside those scopes.

| Game-thread scope | Work items | Inclusive time per item |
|---|---:|---:|
| `NexusSpatial_QueryCandidates` | 4 | 2.2–4.5 µs |
| `NexusSpatial_QuerySharedNavigation` with scoring | 4 non-idle slices | 5.0–13.8 µs |
| `NexusSpatial_QueryRays` | 12 | 0.1–3.4 µs |

The trace-enabled whole-query times were 0.375 ms for calibration, 0.127 ms for the ridge-winning pass, and 0.060 ms for the cover-winning pass. The capture records fixture observations on one machine.

Standalone Debug, Release, and MSVC AddressSanitizer each passed 8 of 8 tests. Unreal Development Editor and Win64 Shipping passed. `FinalNative` ran Overwatch, OverwatchPreview, and the legacy EditorPreview with `-NexusSpatialRequireNative` and passed all three. `FinalRegression` passed 168 of 168 NexusAI tests with 12 warning-only results and zero skips. Logs contained no assertions, ensures, access violations, or crash markers. Warnings included transient Crowd Manager startup, Unreal's non-preferred MSVC and legacy include-order notices, ToolMenus, and existing temporary-directory cleanup.

## Manual viewport check

1. Open `NexusAIExample.uproject` with `NexusAI`, `NexusNavQueryUnreal`, and `NexusPhysicsQueryUnreal` enabled. Open a map with a built Recast navmesh and a registered procedural tile. The tile publisher must provide current terrain or cover at the exact announced revision. Use a tile with both crest terrain and cover when comparing all three modes.
2. Place and select **Nexus Spatial Query Preview** inside the tile. Choose **Query Asset** and select the Cover and Firing Position assets in turn. Run **Run Preview** with a target offset facing the wall. Expect a cover candidate and an elevated firing pose in views with the fixture's wall geometry.
3. Choose **Overwatch** and set 1–8 **Observation Samples** with positive weights. Offsets are relative to the marker in centimetres, and radius and eye height are in metres. Aim across the terrain toward open and occluded points. Enable **Show Rays**, then select **Run Preview**.
4. Inspect the selected positions and eye points, blue clear rays, red blocked rays, visible fraction, and path cost. Check the nav and terrain revisions in **Preview Status**. Exchange the visible and occluded sample weights to see scoring change on the next run. When changing collision geometry, advance the tile's source revision before running again. Use **Cancel Preview** or remove the marker to exercise retirement.

The native fixtures construct their procedural world in automation. The viewport check uses the project's own published tile and geometry, so its winner depends on that scene. Track-driven scoring, tree-line extraction, separate foliage transmittance, continuous viewsheds, squad positioning, and reusable overwatch authoring remain deferred.
