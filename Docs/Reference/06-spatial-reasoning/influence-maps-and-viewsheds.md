---
title: Influence maps and viewsheds
status: draft
owner: AI team
last-updated: 2026-11-25
depends-on: [terrain-analysis.md, ../03-memory-beliefs/navmesh-particle-filter.md]
related-adrs: [adr-0007-navmesh-particle-beliefs]
---

# Influence maps and viewsheds

## Purpose

Coarse spatial grids that summarise "how dangerous / controlled / observed is this place" for squads and factions. They feed path cost profiles, TQS tests, squad sensors and negative evidence for beliefs.

## Responsibilities / Non-goals

**Responsibilities**
- Threat map (from beliefs), danger memory map (from episodes), control map (squad/faction territory).
- Squad viewshed (what we observe → negative evidence).
- Estimated **enemy viewshed** (what they can probably see → dead ground for manoeuvre).
- Hazard fields are separate (environment awareness) but exposed through the same sampling API.

**Non-goals**
- Exact visibility (rays). Viewsheds are approximations; confirmation uses rays via TQS/vision.

## Concepts

| Layer | Owner | Built from | Decay |
|---|---|---|---|
| Threat | Squad | Hostile tracks / hypothesis modes × weapon range × coarse LOS | Rebuilt 1–2 Hz |
| Danger memory | Squad + faction | Episodes: hits, deaths, kill zones | Hours (faction), minutes (squad) |
| Control | Faction | Territory, squads present | Slow |
| Squad viewshed | Squad | Members' eyes + view dirs + horizon + portals + foliage | Rebuilt 2–4 Hz |
| Enemy viewshed | Squad | Enemy hypothesis clusters weighted by probability | Rebuilt 1–2 Hz while engaged |
| Cleared / searched | Squad | Search and CQB progress | Minutes; invalidated by sounds |

## Data

Sketch:

```cpp
struct FInfluenceGrid {
    FIntPoint Origin;        // world cell coords
    uint16    SizeX, SizeY;  // local window around squad (e.g. 128×128 at 2–4 m)
    float     CellSize;
    TArray<uint8> Values;    // quantized 0..255
    uint32    BuildTick;
};

struct FSquadSpatialState {
    FInfluenceGrid Threat;
    FInfluenceGrid Viewshed;       // our observation
    FInfluenceGrid EnemyViewshed;  // estimated enemy observation
    FInfluenceGrid Cleared;        // time-stamped
};
```

Faction-level danger and control are stored on world-graph regions (coarse), plus high-resolution local windows near active squads.

## Runtime

### Threat map

For each hostile track: take its hypothesis modes (≤ 4), for each mode stamp a kernel weighted by mode probability × threat estimate, attenuated by distance vs weapon range, and masked by coarse LOS (horizon test, building footprints).

### Squad viewshed (negative evidence)

```
for each member eye E (head direction, FOV zones):
    for cells C in FOV within view range (light/fog adjusted):
        visible = !HorizonHidden(E, C) && !BuildingBlocked(E, C)
        visibility = visible ? FoliageTransmittance(E, C) : 0
        Viewshed[C] = max(Viewshed[C], visibility)
```

Beliefs downweight particles in cells with high viewshed. High-weight particles get a real ray check from the vision budget at low priority.

### Enemy viewshed

Same algorithm with eye positions sampled from enemy hypothesis modes; each mode contributes visibility × probability. Cells below threshold = **dead ground**. Used by `DeadGroundCorridor`, `InEnemyViewshed`, and the "no open crossing in contact" constraint.

### Sampling API

```cpp
float SampleLayer(const FSquadSpatialState&, ELayer, FVector3f Pos);           // bilinear
float IntegrateAlongPath(const FSquadSpatialState&, ELayer, TConstArrayView<FVector3f> Path);
```

## Interfaces

| Direction | Interface |
|---|---|
| In | Beliefs (tracks, modes), episodes, terrain analysis, room/portal graph, foliage concealment |
| Out | Path cost profiles (as dynamic area cost layer, see [path-cost-profiles.md](path-cost-profiles.md)) |
| Out | TQS tests: `InfluenceMap(layer)`, `InEnemyViewshed`, `PathExposure` |
| Out | Squad sensors: `SquadExposure`, `CoveredApproachExists`, `FlankRisk` |
| Out | Beliefs: negative evidence |

## Parameters

| Parameter | Default | Range | Unit |
|---|---|---|---|
| CellSize (local) | 3 | 2–4 | m |
| WindowSize | 128 | 64–256 | cells |
| ThreatRebuildHz | 2 | 1–4 | Hz |
| ViewshedRebuildHz | 3 | 2–4 | Hz |
| DeadGroundThreshold | 0.15 | 0.05–0.3 | visibility |
| SquadDangerHalfLife / FactionDangerHalfLife | 10 / 360 | — | min |

## Budgets

- Per engaged squad: ≤ 0.1 ms core-time per rebuild for threat + viewsheds (workers).
- Total influence/viewshed work ≤ 0.4 ms avg / 0.6 ms peak core-time per frame.
- Memory: ~16 KB per layer window; ≈ 64 KB per engaged squad.

## Failure modes & fallbacks

| Failure | Fallback |
|---|---|
| Too many engaged squads | Lower rebuild rate by relevance; far-tier squads use region-level values only |
| Tile data missing | Treat as unknown (neutral), not as safe |

## Debugging

Overlay per layer with colour ramp, rebuild tick, contributing tracks/eyes. Toggle "enemy viewshed vs truth" (dev only) to validate the estimate.

## Tests & KPIs

- Enemy viewshed correctness vs ray ground truth on fixtures: precision of "dead ground" ≥ 90%.
- Negative evidence: particles in fully observed empty cells lose weight within one rebuild.
- KPI: rebuild time per squad, number of engaged squads.

## Modding

Layer kernels and decay rates are data. Mods can add layers (e.g. "radiation fear") via the hazard field API.

## Open questions

- GPU compute for viewsheds on dedicated servers with many squads?

## See also

- [terrain-analysis.md](terrain-analysis.md), [path-cost-profiles.md](path-cost-profiles.md)
- [tqs/tests.md](tqs/tests.md)
- `03-memory-beliefs/navmesh-particle-filter.md`
