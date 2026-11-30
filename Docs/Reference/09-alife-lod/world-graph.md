---
title: World graph
status: draft
owner: AI team
last-updated: 2026-11-25
depends-on: [records-and-persistence.md, ../06-spatial-reasoning/tactical-data-generation.md]
related-adrs: [adr-0008-discrete-event-alife]
---

# World graph

## Purpose

The **World Graph** is A-Life's coarse map of the entire procedural world. It exists for the whole world from
world generation onward — long before (and independently of) detailed tile streaming — so that very-far
simulation (travel, activities, encounters, economy) can run everywhere.

## Responsibilities / Non-goals

**Responsibilities**
- Generate regions, POIs, activity sites (smart terrains) and the travel network from the world seed.
- Hold dynamic world state: faction control, danger memory, corpses, prisoners, trader stock, active events.
- Refine coarse slot positions when tiles stream in; store refined positions.
- Provide routing costs per faction view.

**Non-goals**
- Fine navigation (Recast navmesh is a separate system; we only consume paths).
- Rendering/geometry of POIs.

## Concepts

```
Regions (~250–500 m cells)
  biome, danger level, anomaly density, resource value, faction control, shelter availability

POIs
  camps, villages, factories, bunkers, labs, traders, mutant lairs, loot sites, extraction points,
  jails (prison slots, guard posts), shelters (emission)

Activity sites ("smart terrains")
  per POI from templates: job slots with type + rough position
  e.g. Guard(2), Campfire(4), Sleep(6), Patrol route, Sniper nest, Trader, Workbench, Prison(4)

Travel network
  roads, trails, rivers, region-to-region links
  edge cost = length × terrain cost × danger (per faction view) × exposure
```

## Data

```cpp
// Sketch
struct FWgRegion {
    uint32  Id;
    FBox2f  Bounds;
    uint8   Biome;
    float   AnomalyDensity, ResourceValue;
    uint16  ControllingFaction;           // 0 = none
    float   DangerByFaction[MaxFactions]; // memory: deaths, hazards, player activity
    uint16  ShelterCapacity;
    uint32  FirstPoi, NumPois;
};

struct FWgPoi {
    uint32  Id; uint16 Type; uint32 Region;
    FVector3f Pos;                        // coarse at generation, refined on stream-in
    uint16  OwnerFaction;
    uint32  FirstSlot, NumSlots;
    uint32  Flags;                        // Shelter, Trader, Jail, Lair, Extraction...
    uint32  TemplateId;
};

struct FWgSlot {
    uint32  Id; uint32 Poi;
    uint16  ActivityType;                 // Guard, Campfire, Sleep, Patrol, Prison, Trader...
    FVector3f CoarsePos;
    FVector3f RefinedPos; FQuat4f RefinedRot;
    bool    bRefined; bool bValid;
    uint32  ReservedBy;                   // squad / agent record
};

struct FWgEdge {
    uint32 A, B;                          // node ids (POI or junction)
    float  Length;
    uint8  Type;                          // Road, Trail, River, OffRoad
    float  TerrainCost;
    float  ExposureCost;
    uint32 Flags;                         // Blocked, Bridge, Checkpoint
};
```

## Runtime

### Generation (world seed)

1. Region grid from world size; biome and resource fields from the world generator.
2. POIs placed by generator rules (density per biome, distance constraints, faction home regions).
3. Activity slots instantiated from POI templates (coarse 2D positions).
4. Travel network: roads/trails from world gen + region links; edge costs from coarse terrain.
5. **Reachability guarantee**: faction bases connected to their POIs, or marked isolated.
6. Legends seeded here too (see `records-and-persistence.md`).

### Stream-in refinement

When a tile streams in:
- Each slot in the tile is snapped to the navmesh and validated (reachable, clearance, slope, sittable surface).
- Invalid slot → template alternate; else mark invalid and log for content fixes.
- Edge costs refined (a road actually blocked by a fallen bridge → `Blocked`/high cost).
- Refined data is **stored**; later promotions use it (consistency).

### Routing

A* over the travel network with faction-specific costs:

```
Cost(edge, faction) = Length × TerrainCost
                    × (1 + DangerWeight × Danger[region][faction])
                    × (1 + EnemyTerritoryWeight × IsHostileControl(region, faction))
                    + HazardCost(edge)                          // moving hazards, known anomalies
```

Duty avoids Freedom territory, bandits avoid military checkpoints, everyone avoids recent danger.

### Dynamic state updates

| Event | Update |
|---|---|
| Combat (any tier) | Region danger for involved factions, corpse records |
| Faction takes POI | `OwnerFaction`, region control recomputed |
| Hazard moves | Edge hazard costs along forecast corridor |
| Emission | Shelter reservations, aftermath anomalies |

## Interfaces

| Direction | Interface |
|---|---|
| In | World seed, generator outputs, tile stream-in events, A-Life events |
| Out | Routing API, slot reservation API, region/POI queries for goals, danger/control maps for TQS/nav costs |

## Parameters

| Name | Default | Range | Unit |
|---|---|---|---|
| `RegionSize` | 300 | 200–600 | m |
| `DangerDecayHalfLife` | 6 | 1–48 | game hours |
| `DangerWeight` | 2.0 | 0–5 | factor |
| `EnemyTerritoryWeight` | 1.5 | 0–5 | factor |
| `SlotRefineMaxSnap` | 3 | 1–10 | m |

## Budgets

- Memory: graph + dynamic state ~3 MB for a large world.
- Routing query (A* on graph): ≤ 50 µs typical; cached per (faction, origin, destination) for 1 game hour.
- Stream-in refinement: on worker threads, ≤ 1 ms per tile.

## Failure modes & fallbacks

| Failure | Fallback |
|---|---|
| Slot cannot be refined | Template alternate → invalid + log; A-Life skips slot |
| Route impossible (blocked) | Next best goal; mark edge blocked for faction until changed |
| POI isolated by generation | Marked; factions don't target it (or use off-road edges) |

## Debugging

- A-Life map: regions (control/danger heatmap), POIs, slots (refined/invalid), edges coloured by cost per faction.
- Route inspector: path, cost breakdown per edge.

## Tests & KPIs

- Generation determinism: same seed → identical graph hash.
- Reachability: every faction base reaches ≥ N POIs.
- Refinement: ≥ 98% slots valid on stream-in for shipped templates.
- KPI: invalid slot rate per template; routing cache hit rate.

## Modding

POI templates, slot types, region/biome rules and edge cost weights are data. Mods add POI templates and
activity slot types; generator rules can be layered.

## Open questions

- Region size per biome (dense urban vs open steppe)?

## See also

- `goals-and-routing.md`, `economy-population-events.md`, `13-daily-life/activities-and-smart-objects.md`
