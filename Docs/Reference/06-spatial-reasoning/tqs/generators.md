---
title: TQS generators
status: draft
owner: AI team
last-updated: 2026-11-25
depends-on: [tqs-overview.md]
related-adrs: [adr-0005-own-tqs-instead-of-eqs]
---

# TQS generators

## Purpose

Generators produce the candidate set a query scores. They must be cheap (no rays, no paths — one documented exception), deterministic (stable order) and capped. All generators write into the same SoA candidate buffer (`FTqsCandidates`, cap 256).

## Responsibilities / Non-goals

- **Responsibilities:** produce candidates with position, normal, NavPoly, RefId, flags; respect caps; deterministic order; belief-based contexts only.
- **Non-goals:** scoring (tests), rays and paths (Nav/Ray stages), reservations (tests filter them).

## Contract

Sketch:

```cpp
// Registered by name; params cooked into a blob with a declared layout.
using FTqsGenerateFn = void(*)(const FTqsCtx& Ctx, const void* Params, FTqsCandidates& Out);

struct FTqsGeneratorInfo {
    FName Name; FParamLayout Layout; uint16 MaxOutput; bool bProducesEntities; ECostClass Cost; // Cheap, except DeadGroundCorridor (Nav)
};
```

Rules:
- Append candidates in **deterministic order** (sorted by RefId or grid order).
- Respect `Out.Capacity`; if over, keep the best by a cheap generator-specific pre-score (documented per generator).
- Set `NavPoly` for every point candidate (needed by Nav stage lookups).
- Never read ground truth; contexts come from beliefs.

## Catalogue

### CoverPoints
- **Params:** `Radius` (m, 5–80, default 25), `Center` ctx (default Querier), `MinProtection` (0..1, default 0), `HeightClass` (Any/Low/High).
- **Cost class:** Cheap. **Contexts:** Querier, Objective, SquadLeader.
- **Algorithm:** query per-tile cover hash cells overlapping the radius; skip `Invalid` points; append sorted by point Id.
- **Output:** cover point position, normal, `CoverMask`, flags, `RefId` = cover point id.
- **Typical use:** FindCover, FindFiringPosition, BoundPoint, Security.
- **Pitfalls:** tiles with pending tactical data return nothing — combine with `TerrainSamples` outdoors. Over-cap in dense ruins: pre-score by protection × mask popcount.

### TerrainSamples
- **Params:** `Radius` (m, 10–150, default 25), `Spacing` (m, 2–8, default 4), `Center` ctx.
- **Cost class:** Cheap. **Contexts:** Querier, Objective.
- **Algorithm:** iterate terrain cells in radius on a grid at `Spacing`; keep cells on navmesh (NavPoly lookup) with walkable slope.
- **Output:** cell centers; `CoverMask` synthesised from horizon (directions where horizon hides a standing target).
- **Typical use:** open-field cover, overwatch, dead ground.
- **Pitfalls:** large radius × small spacing explodes count — cap pre-score by concealment + horizon cover.

### NavRing
- **Params:** `Center` ctx, `RMin`/`RMax` (m, 0–100), `Count` (8–64), `AngularJitter` (deg, 0–15, seeded).
- **Cost class:** Cheap (nav point projection only). **Contexts:** PrimaryThreat, track hypothesis mode, stimulus point.
- **Algorithm:** sample angles × radii, project to nearest nav poly within 2 m, drop failures.
- **Output:** points with NavPoly; `RefId` = sample index.
- **Typical use:** Encircle ring, Investigate, Search, FindViewpoint.
- **Pitfalls:** projections may cluster on one side of walls — test `SquadSpacing`/angular spread.

### PortalPoints
- **Params:** `Building` or `Room` ctx, `Types` mask (Door, Window, Doorway, Stairs, Hole), `IncludeCorners` (bool).
- **Cost class:** Cheap. **Contexts:** Objective (building), track hypothesis room.
- **Algorithm:** read CQB graph portals of the building/room; outside-facing side for entries; add dominant corners if requested.
- **Output:** portal centers (outside offset 1 m), normal, `RefId` = portal id, flags (type, state).
- **Typical use:** SelectEntry, ClearRoom, window firing positions.
- **Pitfalls:** locked doors are still candidates — filter by state test when needed.

### StackSlots
- **Params:** `Portal`, `Side` (Hinge/Opposite/Auto), `Count` (2–6), `Spacing` (m, 0.6–1.2, default 0.8).
- **Cost class:** Cheap. **Contexts:** chosen entry portal.
- **Algorithm:** walk the wall beside the portal on the chosen side along navmesh edge; place slots at spacing; validate clearance flags from tactical data.
- **Output:** ordered stack positions (slot 0 nearest door).
- **Typical use:** StackPositions.
- **Pitfalls:** walls shorter than Count×Spacing → fewer slots; operator must handle partial stacks.

### PathPoints
- **Params:** `Path` handle, `Spacing` (m, 2–20), `From`/`To` along-path (m).
- **Cost class:** Cheap. **Contexts:** route of element, expected enemy route.
- **Algorithm:** sample corridor polyline; add lateral offsets (±2 m) optionally.
- **Output:** points ordered along path.
- **Typical use:** BoundPoint (progress), FindAmbushPoint (kill zone line).
- **Pitfalls:** stale path handles after re-path → generator returns empty.

### MilitaryCrest
- **Params:** `Facing` ctx (threat/sector), `Radius` (m, 20–200), `MaxBelowCrest` (m, 1–5).
- **Cost class:** Cheap. **Contexts:** PrimaryThreat, AssignedSector.
- **Algorithm:** terrain feature cells tagged MilitaryCrest with facing bucket matching ctx direction.
- **Output:** cell points with facing.
- **Typical use:** FindOverwatch, Observe, Security.
- **Pitfalls:** flat terrain yields nothing — combine with CoverPoints.

### TreeLineEdge
- **Params:** `Radius` (m), `Side` (Inside/Outside, default Inside 2 m).
- **Cost class:** Cheap. **Contexts:** Querier, Objective.
- **Algorithm:** sample tree-line polylines from terrain features; offset inside forest.
- **Output:** concealed edge points facing open area.
- **Typical use:** concealed firing positions, ambush, overwatch.
- **Pitfalls:** concealment ≠ cover; pair with Protection/CoversFrom tests.

### CoveredLine
- **Params:** `Radius`, `Types` (Ditch, Wall, Hedge, Embankment), `Spacing` (m).
- **Cost class:** Cheap.
- **Algorithm:** sample covered-line polylines; snap to navmesh.
- **Output:** points along cover lines, normal toward protected side.
- **Typical use:** bounding, approach routes.
- **Pitfalls:** direction of protection depends on threat side — use CoversFrom.

### DeadGroundCorridor
- **Params:** `Bearing` ctx (enemy cluster), `MaxLength` (m, 50–600), `Profile` (default MinExposure), `EndCount` (2–8).
- **Cost class:** **Nav** (the only generator with a Nav step).
- **Algorithm:** one bounded Dijkstra from querier with the enemy viewshed as cost layer; pick end polys with flank angle 60–120° to the enemy; backtrack 4–8 waypoints.
- **Output:** end candidates (RefId → corridor id) + waypoint list on the result.
- **Typical use:** FixAndFlank, CloseViaDeadGround, counter-sniper.
- **Pitfalls:** stale enemy viewshed → route exposed; re-run when viewshed rebuilds.

### HypothesisModes
- **Params:** `Track` ctx, `MaxModes` (1–4), `IncludeTopParticles` (0–16).
- **Cost class:** Cheap. **Contexts:** any hostile track.
- **Algorithm:** read cached clusters from particle filter; optionally top-weight particles.
- **Output:** positions with `Score` prior = weight.
- **Typical use:** FindSearchPoint, GrenadeArc target, FindViewpoint.
- **Pitfalls:** empty when track is Visible (use track position instead).

### UnobservedCells
- **Params:** `Radius`, `MinParticleWeight` (0..1), `MaxCells` (≤ 64).
- **Cost class:** Cheap. **Contexts:** squad viewshed + track.
- **Algorithm:** cells with viewshed < threshold and particle weight ≥ min.
- **Output:** cell centers.
- **Typical use:** search sweeps.
- **Pitfalls:** viewshed lag; combine with `Unsearched`.

### ArcSamples
- **Params:** `Target` ctx, `Item` (frag, molotov, smoke, flash), `Speeds` (3–6), `Angles` (4–8).
- **Cost class:** Cheap (analytic ballistic prediction).
- **Algorithm:** for each speed × angle, predict landing + simple bounce/roll; keep landings within item radius of target.
- **Output:** `Pos` = predicted landing, `RefId` encodes arc; Ray stage sweeps arc (`ArcClear`).
- **Typical use:** GrenadeArc, SmokeThrow.
- **Pitfalls:** indoor ceilings — always require `ArcClear`.

### WindUpwindPoints
- **Params:** `Line` (route start/end vs enemy), `Wind` (from field), `Offsets` (m, 2–20), `DriftTime` (s, 2–8).
- **Cost class:** Cheap.
- **Algorithm:** project release points upwind so the predicted smoke plume after `DriftTime` covers the sightline segment.
- **Output:** release points.
- **Typical use:** SmokeScreenPlacement.
- **Pitfalls:** gusty/variable wind — use wider coverage scoring.

### SpawnPoints
- **Params:** `GraphPosition`, `Radius` (m, 10–80), `Count` (8–64).
- **Cost class:** Cheap.
- **Algorithm:** nav samples near the A-Life position, biased to road/slot positions for the activity.
- **Output:** candidate materialisation points.
- **Typical use:** MaterializePoint (needs `NotVisibleToPlayers`).
- **Pitfalls:** must never skip the visibility ray test.

### EscapeRing
- **Params:** `Hazard` ctx, `TimeBudget` (s), `RingCount` (8–16), `IncludeRoomExits`, `NearestCover` (0–4).
- **Cost class:** Cheap; **precomputed per agent** each tick when hazards are near.
- **Algorithm:** ring at sprint-reachable radius, current room exit portals, nearest cover points.
- **Output:** escape candidates.
- **Typical use:** HazardEscape (Emergency).
- **Pitfalls:** never allow generation latency — use cached ring.

### Entities
- **Params:** `Filter` (HostileTracks, Teammates, Items, Bodies, Jobs), `MaxCount` (≤ 32).
- **Cost class:** Cheap.
- **Algorithm:** iterate beliefs / inventory / job board; positions from beliefs.
- **Output:** entity candidates (`RefId` = track/entity/job id).
- **Typical use:** spatially filtered target selection, heal target, loot.
- **Pitfalls:** stale entity handles — validate generation-safe handles.

### SlotsOfActivity
- **Params:** `Activity`, `Radius`, `Faction`.
- **Cost class:** Cheap.
- **Algorithm:** smart-object index lookup.
- **Output:** slot positions (`RefId` = slot id).
- **Typical use:** daily life assignment.
- **Pitfalls:** slots awaiting stream-in refinement are skipped.

## Budgets

Generators run in the cheap stage: target ≤ 20 µs per query (DeadGroundCorridor: Nav budget, ≤ 0.15 ms).

## Failure modes & fallbacks

Empty generation → query result `Empty`; callers have documented fallbacks (see [query-catalogue.md](query-catalogue.md)).

## Debugging

TQS debugger shows per-generator candidate counts, pre-score cut counts, generation time.

## Tests & KPIs

- Determinism: same inputs → same candidate order.
- Caps respected; NavPoly valid for all point candidates.
- KPI: average candidates per generator, cap-hit rate.

## Modding

New generators require C++ registration (hash-checked registry). Existing ones are parameterised in data.

## See also

[tests.md](tests.md), [query-catalogue.md](query-catalogue.md)
