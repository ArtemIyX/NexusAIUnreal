---
title: Path cost profiles (exposure-aware pathfinding through INavQuery)
status: draft
owner: AI team
last-updated: 2026-11-25
depends-on: [../01-core-runtime/ports-and-contracts.md, influence-maps-and-viewsheds.md]
related-adrs: [adr-0001-ports-and-async-tickets]
---

# Path cost profiles

## Purpose

Navigation uses Recast as a **path provider only**. The AI never implements pathfinding algorithms. What the AI owns is **what a path should cost**: cost profiles that turn tactical knowledge (threat, exposure, concealment, danger, hazards) into area costs and dynamic cost layers, passed to `INavQuery::FindPath`. Flanking, sneaking and retreating fall out of choosing the right profile.

## Responsibilities / Non-goals

**Responsibilities**
- Define cost profiles as data (Assault, Sneak, Retreat, Bounding, MinExposure, Travel, Creature variants).
- Build the per-request cost context: static area costs + dynamic layers (influence maps, hazards, enemy viewshed).
- Provide bounded Dijkstra requests (one-to-many distances) for TQS `NavDistance` / `PathExposure`.

**Non-goals**
- Path search algorithm, navmesh building, tile streaming, corridor optimisation internals (Recast/Detour via `INavQuery`).

## Concepts

```
cost(edge) = length
           × AreaCost(area type: road, grass, mud, water, rubble, stairs, link type)
           + wThreat      × ThreatLayer
           + wExposure    × EnemyViewshedLayer
           + wOpen        × (1 − Concealment)
           − wConcealment × Concealment          (clamped so cost stays ≥ length × minFactor)
           + wDanger      × DangerMemoryLayer
           + wHazard      × HazardFields(t)       (fire, gas, radiation, anomalies; forecast)
           + LinkCost(vault/climb/door: time + vulnerability)
```

The cost must stay positive and ≥ `length × MinFactor` so the provider's search stays admissible.

## Data

Sketch:

```cpp
struct FPathCostProfile {
    FName Id;                              // "MinExposure", "Sneak", ...
    float AreaCost[MaxAreaTypes];          // static per nav area type
    float wThreat, wExposure, wOpen, wConcealment, wDanger, wHazard;
    float LinkCostScale[MaxLinkTypes];     // vault, climb, door, window, jumpgap, ...
    float MinFactor;                       // lower bound multiplier
    uint32 ForbiddenAreas;                 // bitmask (e.g. deep water for heavy agents)
};

struct FPathRequest {
    uint32 Agent; FVector3f From, To;
    FName  ProfileId;
    uint8  AgentSize;                      // nav agent class (human, small, medium, large creature)
    const FSquadSpatialState* Spatial;     // dynamic layers (read-only snapshot)
    float  ForecastTime;                   // hazards evaluated at arrival-time estimate
};
```

## Runtime

1. Verb or TQS asks for a path: `Nav->FindPath(request) → FTicket`.
2. The nav port implementation (Recast-based) evaluates edge costs via a **cost callback** that samples dynamic layers (bilinear, cached per poly per request).
3. Result: corridor (poly list + nav links) delivered via ticket.
4. TQS uses `BoundedDijkstra(from, maxCost, profile)` → distance + accumulated exposure per poly, then looks up candidates by `NavPoly`. One Dijkstra serves 256 candidates.

**Caching:** dynamic-layer samples per poly are cached for the duration of one request batch. Dijkstra results are shared between queries from the same origin/profile within a tick.

### Profiles

| Profile | Use | Character |
|---|---|---|
| Travel | Peaceful movement | Roads cheap, terrain cost only |
| Assault | Pushing | Distance matters most, some exposure |
| MinExposure | Flanking, approach | Strong enemy-viewshed and threat weights, concealment bonus |
| Sneak | Stealth | Concealment, quiet surfaces (no water/metal), avoid lit areas |
| Retreat | Withdrawal | Exposure + distance away from threat |
| Bounding | Cover-to-cover | Prefers covered lines, cover points |
| Creature.* | Per species | Water, climbing, size, scent (downwind bias for predators) |

## Interfaces

| Direction | Interface |
|---|---|
| Out | `INavQuery::FindPath`, `INavQuery::BoundedDijkstra`, `INavQuery::Raycast` (all ticketed) |
| In | Influence maps, viewsheds, hazard fields, terrain concealment |
| In | Callers: movement verbs, TQS, HTN `MoveElement`, A-Life (world-graph routing uses its own coarse costs) |

## Parameters

Profiles are data assets with ranges validated at cook (weights 0–20; MinFactor 0.5–1.0).

## Budgets

- Path request: provider-dependent; AI budget accounts ≤ 0.2 ms core-time per typical request.
- Bounded Dijkstra: ≤ 0.15 ms per request, ≤ 8 per tick (min spec).
- Cost callback: no allocation, ≤ 50 ns per poly sample.

## Failure modes & fallbacks

| Failure | Fallback |
|---|---|
| No path | Ticket returns `NotFound`; verb fails → utility/HTN replan |
| Layers missing | Use static area costs only |
| Path through forecast hazard unavoidable | Return path with `HazardRisk` flag; caller decides |

## Debugging

Path overlay coloured by per-edge cost component; side-by-side compare of two profiles for the same request; Dijkstra heatmap.

## Tests & KPIs

- MinExposure path exposure ≤ Assault path exposure on fixtures (metamorphic).
- Cost always ≥ length × MinFactor (property test).
- KPI: path requests per tick, cache hit rate, average exposure of flank routes.

## Modding

Profiles are data. Mods add new area types (via POI templates) and new profiles.

## Open questions

- Time-dependent costs (fire forecast) beyond a single arrival-time estimate.

## See also

- [influence-maps-and-viewsheds.md](influence-maps-and-viewsheds.md), [nav-links.md](nav-links.md)
- [tqs/service-batching-cache.md](tqs/service-batching-cache.md)
