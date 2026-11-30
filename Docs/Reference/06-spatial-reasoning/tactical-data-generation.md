---
title: Tactical data generation (cover points, per-tile tactical data)
status: draft
owner: AI team
last-updated: 2026-11-25
depends-on: [../01-core-runtime/ports-and-contracts.md, terrain-analysis.md, cqb-room-portal-graph.md]
related-adrs: [adr-0005-own-tqs-instead-of-eqs, adr-0006-foliage-density-field]
---

# Tactical data generation

## Purpose

The world is procedurally generated, so nothing tactical can be hand-placed. This system **generates tactical data for every world tile when it streams in**: cover points, window/door/corner points, vantage points, and links to terrain analysis data. Everything spatial in the AI (TQS, cover decisions, peeking, CQB, bounding, sound portals) consumes this data.

## Responsibilities / Non-goals

**Responsibilities**
- Generate cover points from Box3D geometry plus the navmesh, per tile, on a worker thread.
- Classify each cover point: height, protected directions, peek options, material protection.
- Produce special points: corners, windows, doors, vantage points.
- Register cover points in a per-tile spatial hash and keep them valid when geometry changes (destruction).
- Hand the data to TQS generators and the debug views.

**Non-goals**
- Terrain analysis (horizon, crests, tree lines): see [terrain-analysis.md](terrain-analysis.md).
- Room/portal graph: see [cqb-room-portal-graph.md](cqb-room-portal-graph.md).
- Navmesh generation: Recast does that; we only read polygons through `INavQuery`.

## Concepts

| Term | Meaning |
|---|---|
| Cover point | A position on the navmesh next to an obstacle that blocks fire in some directions |
| Covered direction mask | 16 directions (22.5° each). A bit is set when that direction is blocked at the relevant height |
| Height class | Low (crouch, ~0.9 m) or High (stand, ~1.7 m) |
| Peek flags | PeekLeft, PeekRight, PeekOver: can the agent expose itself to fire from here |
| Protection | Ballistic class of the blocking material: foliage = concealment only (0), wood, brick, concrete (max) |
| Special point | Corner, Window, Door, Vantage |

**Cover vs concealment:** foliage hides (perception) but doesn't stop bullets (ballistics). A cover point behind a bush gets `Protection = 0` and is useful only for hiding.

## Data

Sketch:

```cpp
struct FCoverPoint {
    FVector3f Pos;            // on navmesh
    FVector3f Normal;         // facing away from obstacle
    uint32    NavPoly;
    uint16    RoomId;         // 0 = outdoors (CQB graph)
    uint16    CoveredDirMask; // 16 directions
    uint8     HeightClass;    // Low | High
    uint8     PeekFlags;      // PeekLeft | PeekRight | PeekOver
    uint8     Protection;     // 0 foliage .. 255 concrete
    uint8     Flags;          // Corner, Window, Door, Vantage, Destructible
    uint32    SourceBodyId;   // Box3D body, for invalidation
    uint32    Id;             // stable within the tile: (TileId << 16) | index
};

struct FTileTacticalData {
    FTileId                 Tile;
    TArray<FCoverPoint>     CoverPoints;
    FSpatialHash2D          CoverHash;     // cell ~4 m
    TMultiMap<uint32,int32> BodyToPoints;  // invalidation index
    uint32                  GenerationHash;// seed + geometry hash, for determinism checks
};
```

## Runtime

### Generation pipeline (per tile, worker thread)

```
Tile streamed in (geometry + Recast tile ready)
  1. Collect navmesh boundary edges adjacent to obstacles (skip drop-off edges)
  2. Sample points along edges every ~0.75 m, offset 0.35 m from obstacle
  3. Height test: short rays toward obstacle at 0.9 m and 1.6 m → HeightClass
  4. Direction fan: 16 rays outward at chest height (5–15 m) → CoveredDirMask
  5. Edge-end lateral clearance tests → PeekLeft / PeekRight; low cover → PeekOver
  6. Box3D material of hit body → Protection
  7. Merge near-duplicate points (< 0.5 m, same normal) → keep best mask
  8. Special points: door/window markers + portal graph → Door/Window; corners from
     edge-end peek flags; crest cells from terrain analysis → Vantage
  9. Build CoverHash, BodyToPoints; publish FTileTacticalData (atomic swap)
```

All physics queries go through `IPhysicsQuery` in **batched form** (one ray batch per step per tile), never synchronous.

### Invalidation (dynamic world)

- Box3D destruction / body moved / body removed → event with `BodyId`.
- `BodyToPoints` gives affected points. Regenerate only the cells (4 m) around them, on a worker.
- During regeneration, affected points are flagged `Invalid`. TQS filters them out, and reservations on them are released with reason `CoverInvalidated`.

### Determinism

Generation uses only tile geometry and the world seed, with stable iteration order (sorted edges), so the same seed gives the same cover points and IDs. Replays and tests depend on this.

## Interfaces

| Direction | Interface | Content |
|---|---|---|
| In | `IPhysicsQuery` | Ray batches, material lookup |
| In | `INavQuery` | Tile polygons, boundary edges, nearest poly |
| In | Terrain analysis | Crest/vantage cells |
| In | Room/portal graph | RoomId, door/window markers |
| Out | TQS | `CoverPoints` generator, `CoversFrom`, `NotReserved` tests |
| Out | Reservations | Cover point IDs as reservable slots |
| Out | Debug | Cover point overlay with masks |

## Parameters

| Parameter | Default | Range | Unit |
|---|---|---|---|
| EdgeSampleSpacing | 0.75 | 0.5–1.5 | m |
| ObstacleOffset | 0.35 | 0.25–0.5 | m |
| LowCoverHeight / HighCoverHeight | 0.9 / 1.6 | — | m |
| DirectionFanLength | 10 | 5–15 | m |
| MergeDistance | 0.5 | 0.3–1.0 | m |
| InvalidationCellSize | 4 | 2–8 | m |

## Budgets

- Generation per tile: target ≤ 15 ms core-time on workers, spread over several frames. Never on the AI thread.
- Memory: part of the ~300 KB per tile tactical budget (see [performance budgets](../16-performance/budgets.md)).
- Invalidation: ≤ 1 ms core-time per destruction event.

## Failure modes & fallbacks

| Failure | Fallback |
|---|---|
| Tile streamed but generation not finished | TQS uses terrain samples and nav ring only; logs `TacticalDataPending` |
| Too many points (dense ruins) | Keep top-N per cell by protection × mask quality |
| Geometry conflicts (procedural) | Discard point, log for content review |

## Debugging

- Overlay: cover points as arrows, 16-direction mask as a rosette, colour by protection, peek flags as small markers.
- Per-tile stats: point count, generation time, invalid count.
- "Why no cover here?" tool: shows edge samples and the reason each was discarded.

## Tests & KPIs

- Golden tests: fixed tile geometry → exact cover point set (hash).
- Property: every cover point lies on navmesh, outside geometry, with at least one covered direction.
- Invalidation: destroying a wall removes its points within N frames, and releases reservations.
- KPIs: points per tile, generation ms, % points ever used by TQS (dead data detection).

## Modding

Mods add new material protection classes and new special-point markers in POI templates. Generation rules (spacing, heights) are data, validated at cook.

## Open questions

- Should vehicles and large props generate *dynamic* cover points when they stop?
- Per-faction cover preferences (e.g. avoid explosive barrels) as tags on points?

## See also

- [terrain-analysis.md](terrain-analysis.md)
- [tqs/generators.md](tqs/generators.md), [tqs/tests.md](tqs/tests.md)
- [cqb-room-portal-graph.md](cqb-room-portal-graph.md)
- [../08-movement-animation/stances-cover-peek.md](../08-movement-animation/stances-cover-peek.md)
