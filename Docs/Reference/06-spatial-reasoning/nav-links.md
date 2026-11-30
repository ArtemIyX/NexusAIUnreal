---
title: Nav links (traversal connections) — AI view
status: draft
owner: AI team
last-updated: 2026-11-25
depends-on: [path-cost-profiles.md]
related-adrs: []
---

# Nav links (AI view)

## Purpose

Nav links (off-mesh connections) let agents vault, climb, jump gaps, drop down, use ladders, open doors, climb through windows and crawl under obstacles. Recast stores and searches them; this document defines **what the AI needs from links**: their generation from procedural geometry, their metadata, their cost and vulnerability, reservations and the handover to the traversal system.

## Responsibilities / Non-goals

**Responsibilities**
- Link detection rules (generated on tile stream-in) and metadata schema.
- Link requirements per agent (encumbrance, injury, size, species capabilities).
- Link costs per cost profile (time + vulnerability).
- Link reservations (one user at a time) and state (door open/locked).

**Non-goals**
- How Recast stores off-mesh connections or searches them.
- Traversal animation execution (see [../08-movement-animation/traversal-and-doors.md](../08-movement-animation/traversal-and-doors.md)).

## Concepts

| Link type | Detected from | Typical requirements |
|---|---|---|
| Vault | Obstacle 0.5–1.2 m high, ≤ 0.6 m deep, landing on navmesh | Not prone, encumbrance ≤ heavy |
| ClimbLow / ClimbHigh | Ledge 1.2–2.2 m with standable top | No arm/leg wound (High), encumbrance |
| JumpGap | Gap ≤ 2.5 m (human), species-specific for creatures | Sprint-capable, no leg wound |
| DropDown | Drop 1–4 m | Fall damage threshold |
| Ladder | Ladder markers | Hands free (weapon slung) |
| Door | Door entity on portal | State-dependent; locked → Breach |
| Window | Window marker on portal, sill height | ClimbThrough |
| CrawlUnder | Clearance 0.5–0.9 m | Prone-capable |
| Breach | Breakable wall/door | Tool or explosive |
| Creature-only | Jump links per species, climb surfaces transitions, burrow entry/exit | Species capability flags |

## Data

Sketch:

```cpp
struct FNavLinkMeta {
    uint32    Id;  ELinkType Type;
    FVector3f Start, End, Normal;
    float     Height, Width;
    uint16    RequirementFlags;   // NotProne, HandsFree, NoLegWound, MaxEncumbrance..., Species mask
    float     BaseTime;           // seconds to traverse
    float     Vulnerability;      // 0..1, can't fire/see well during traversal
    uint32    DoorEntity;         // for Door
    uint16    PortalId;           // CQB graph link
    uint8     NavAgentClasses;    // which nav meshes (human, small, medium, large)
};
```

## Runtime

- **Generation:** on tile stream-in, a detector scans navmesh boundary edges and geometry for patterns above, validates landing points (on navmesh, clearance via physics port sweeps), and registers links with the nav provider plus metadata in our table.
- **Cost:** `LinkCost = BaseTime × LinkCostScale[type] × (1 + Vulnerability × wExposureAtLink)`. Exposure at link comes from the enemy viewshed → avoid vaulting in front of the enemy when an alternative exists.
- **Requirements:** filtered per request (agent capabilities snapshot) so paths never include impossible links.
- **Reservation:** before entering a link, the path follower reserves it (lease ~ traversal time + margin); others queue or replan.
- **Doors:** link state mirrors door state; Locked → link disabled for normal profiles, enabled with Breach cost for agents with tools.

## Interfaces

| Direction | Interface |
|---|---|
| Out | Nav provider (registration), path corridors include link IDs |
| Out | Traversal system (ECS) via movement intents |
| In | Door ECS events, destruction events |
| In | Agent capability snapshot (encumbrance, wounds, species) |

## Parameters

| Parameter | Default | Range |
|---|---|---|
| VaultHeight | 0.5–1.2 m | — |
| JumpGapMax (human) | 2.5 m | 1.5–3.5 |
| DropDownMax | 4 m | 2–6 |
| ReservationMargin | 0.5 s | 0.2–1.0 |

## Budgets

- Generation ≤ 5 ms core-time per tile (workers).
- Memory ~32 B per link; few hundred links per tile.

## Failure modes & fallbacks

| Failure | Fallback |
|---|---|
| Link becomes invalid (geometry change) | Disable, invalidate corridors using it (PathBlocked → local re-path) |
| Reserved link timeout (agent stuck) | Lease expires; anomaly detector logs stuck |

## Debugging

Overlay links by type, requirements, current reservation holder, door state; per-link usage stats.

## Tests & KPIs

- Fixtures for each link type: detection + successful traversal.
- No path includes a link the agent can't use (property test with random capability sets).
- KPI: stuck-at-link rate, links per tile.

## Modding

New link types require a traversal animation set + `TraversalDef` (data); detection rules are data where possible.

## See also

- [cqb-room-portal-graph.md](cqb-room-portal-graph.md), [path-cost-profiles.md](path-cost-profiles.md)
- [../08-movement-animation/traversal-and-doors.md](../08-movement-animation/traversal-and-doors.md)
