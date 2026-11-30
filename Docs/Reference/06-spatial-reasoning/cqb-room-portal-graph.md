---
title: CQB room/portal graph
status: draft
owner: AI team
last-updated: 2026-11-25
depends-on: [tactical-data-generation.md, nav-links.md]
related-adrs: []
---

# CQB room/portal graph

## Purpose

Buildings, tunnels and labs are represented as a **graph of rooms connected by portals** (doors, windows, openings, stairs). One graph serves several systems: CQB tactics (`ClearBuilding`, stack-up, slice the pie), **sound propagation** (portal attenuation, perceived direction = last portal), smell spread indoors, belief particles (rooms as hypothesis regions), cleared-room memory and LOD placement.

## Responsibilities / Non-goals

**Responsibilities**
- Build rooms and portals per building/tunnel when the tile streams in.
- Precompute room-to-room **sound attenuation tables**.
- Track portal state (door open/closed/broken) and refresh dependent data.
- Provide CQB metadata: room type, dominant corners, entry sides, chokepoints, stair links.

**Non-goals**
- Navmesh generation (Recast). We read nav regions and nav links via `INavQuery`.

## Concepts

| Term | Meaning |
|---|---|
| Room | Connected nav region inside a building volume (or a tunnel segment) |
| Portal | Opening between two rooms or room↔outside: door, window, doorway, stairs, hole |
| Portal state | Open, Closed, Locked, Broken (doors); always open (doorways, holes) |
| Dominant corner | Corner position covering most of the room from inside (CQB entry target) |
| Hinge side | Door hinge side (stack-up on the opposite side when applicable) |

## Data

Sketch:

```cpp
struct FRoom {
    uint16 Id; uint32 BuildingId;
    FBox3f Bounds; float FloorHeight;
    uint8  Type;                    // Room, Corridor, Stairwell, Tunnel, Hall
    TArray<uint32> NavPolys;
    TArray<uint16> Portals;
    TArray<FVector3f> DominantCorners;
    float  Area;
};

struct FPortal {
    uint16 Id; uint16 RoomA, RoomB;  // RoomB = 0 → outside
    uint8  Type;                     // Door, Window, Doorway, Stairs, Hole
    uint8  State;                    // Open, Closed, Locked, Broken
    FVector3f Center, Normal; float Width, Height;
    uint32 DoorEntity;               // ECS door, if any
    uint32 NavLinkId;                // traversal link (door/window), if any
    float  AttenuationDb[EnumCount<EPortalState>]; // sound loss per state
};

struct FBuildingGraph {
    uint32 BuildingId;
    TArray<FRoom> Rooms; TArray<FPortal> Portals;
    TArray<float> RoomToRoomDb;     // N×N attenuation table, recomputed on portal change
    TArray<uint16> RoomToRoomExit;  // last portal on best path (perceived sound direction)
};
```

## Runtime

### Build (stream-in, worker)

1. Building volumes from POI templates / procedural generator.
2. Nav polys inside a volume → flood-fill regions separated by door/window markers and narrow openings → rooms.
3. Portals from markers + nav links + narrow passages; outside portals where rooms touch the exterior.
4. Dominant corners: for each room, sample corners, score by visible floor area (coarse 2D visibility in room polygon).
5. Sound tables: all-pairs best path over the portal graph (rooms ≤ ~64 per building; Floyd–Warshall or Dijkstra per room), cost = Σ distance attenuation + portal loss. Store last portal per pair.

### Portal state changes

Door opened/closed/broken (ECS event) → update `FPortal.State` → recompute that building's tables on a worker (≤ 0.2 ms) → notify nav link cost and sound system.

### Consumers

| Consumer | Use |
|---|---|
| Sound propagation | `RoomToRoomDb`, perceived direction = `RoomToRoomExit` portal |
| Smell (indoors) | Slow diffusion along portals |
| Beliefs | Particles indexed by room; "cleared" rooms kill particles |
| Squad HTN (`ClearBuilding`) | Room order (BFS from entry, chokepoint value), stairs handling |
| TQS | `PortalPoints` generator, `StackPositions`, `SelectEntry` |
| Danger memory | Per-portal danger (kill zones at doorways) |
| A-Life / LOD | Building occupancy, prisoner rooms, placement on promotion |

## Interfaces

- In: `INavQuery` (regions, polys, links), POI template markers, ECS door events.
- Out: `FBuildingGraph` read-only snapshots (published by atomic swap per building).

## Parameters

| Parameter | Default | Unit |
|---|---|---|
| DoorClosedLoss | 20 | dB |
| DoorOpenLoss | 3 | dB |
| WindowLoss | 6 | dB |
| WallTransmissionLoss (loud sounds) | 30–45 by material | dB |
| MaxRoomsPerBuilding | 64 | — |

## Budgets

- Build ≤ 5 ms core-time per building (workers).
- Table refresh on door change ≤ 0.2 ms.
- Memory: 64 rooms → 4 K entries × 6 B ≈ 24 KB per large building.

## Failure modes & fallbacks

| Failure | Fallback |
|---|---|
| Ambiguous room split | Merge into one room (safe: sound slightly over-attenuated) |
| > MaxRooms | Split building into sub-graphs connected by stairs/corridors |
| Missing door entity | Treat as doorway (always open) |

## Debugging

Overlay rooms (colour), portals (state), dominant corners, sound path from a source to a listener with dB per segment, cleared state per room.

## Tests & KPIs

- Fixtures: farmhouse, lab corridor, tunnel network → expected rooms/portals.
- Sound: closing a door reduces received dB by ≈ DoorClosedLoss on the path.
- KPI: build time per building, rooms per building.

## Modding

POI templates declare door/window markers and room types; attenuation per material is data.

## See also

- [nav-links.md](nav-links.md), [../08-movement-animation/traversal-and-doors.md](../08-movement-animation/traversal-and-doors.md)
- [tqs/query-catalogue.md](tqs/query-catalogue.md)
