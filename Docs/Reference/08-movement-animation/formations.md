---
title: Formations
status: draft
owner: AI team
last-updated: 2026-11-25
depends-on: [locomotion-and-avoidance.md, intents-and-body-channels.md]
related-adrs: [adr-0003-htn-for-squads]
---

# Formations

## Purpose

Squads (humans) and packs (creatures) move in **formation slots** relative to the leader's route when they are not in contact: column on roads, wedge in open terrain, file in forests and tunnels, travelling overwatch when contact is likely. Formations give believable group movement, sensible spacing (no grenade clustering), sector coverage while moving, and a clean hand-off to combat behaviour: on contact the formation **dissolves** into cover-to-cover movement driven by squad jobs.

## Responsibilities / Non-goals

**Responsibilities**
- Formation shapes as data (`FFormationDef`).
- Slot assignment by role and distance; reassignment after casualties.
- Slot target computation along the leader's path; projection to navmesh.
- Stretch monitoring (leader slows down when the group spreads too far).
- Shape transitions on terrain class or threat change.
- Dissolve on contact and re-form after consolidation.
- Scan sector assignment per slot (each member watches a part of the surroundings).

**Non-goals**
- Combat manoeuvre (bounding overwatch, fix-and-flank): squad HTN domains.
- Path search: Recast via `INavQuery`.
- Local avoidance: ORCA in Flecs (see [locomotion-and-avoidance.md](locomotion-and-avoidance.md)).

## Concepts

| Formation | When | Shape | Default spacing |
|---|---|---|---|
| Column | Roads, low threat, travel | Single file along road edge | 5–10 m |
| File | Forest, tunnels, narrow passages, swamps | Tight single file | 3–5 m |
| Wedge | Open terrain, medium threat | V shape, leader at the apex or second row | 8–15 m |
| Line | Assault line, sweeping a field/search | Abreast | 5–10 m |
| Travelling overwatch | Contact likely | Lead team ahead, trail team 50–100 m behind watching | Team-level |
| Pack arc (creatures) | Hunting approach | Spread arcs, downwind bias, alpha central | Species data |

The **shape is chosen by the squad HTN** operator `SetFormation` using: terrain class (from terrain analysis), contact likelihood (danger maps, intel, recent sounds), doctrine and squad size.

**Roles by slot:** point (front, scans ahead), flank watchers (left/right sectors), MG/support (middle, quick to deploy), leader (where control is best), rear security (last, scans behind).

## Data

Sketch:

```cpp
struct FFormationDef {
    FName Id;                               // "Wedge", "File", ...
    TArray<FVector2f> SlotOffsets;          // (along-path, lateral) relative to leader, metres
    TArray<uint8>     SlotRoles;            // Point, FlankL, FlankR, Support, Leader, Rear
    TArray<FScanSector> SlotSectors;        // relative scan sector per slot
    float SpacingScale = 1.f;               // doctrine multiplier
    float MaxStretch   = 2.f;               // × nominal spacing before leader slows
    float MinSpacing   = 3.f;               // never closer (grenade safety)
};

struct FFormationState {                    // on squad blackboard
    FName  Active;
    uint32 LeaderEntity;
    FPathHandle LeaderPath;
    float  LeaderAlongPath;                 // metres travelled along path
    uint8  SlotOfMember[8];
    float  Stretch;                         // current max deviation / spacing
    uint8  Phase;                           // Forming, Moving, Halted, Dissolved
};
```

## Runtime

### Per squad tick (AI thread, low cost)

1. Leader follows the route corridor with its own move intent (gait from doctrine and threat).
2. For each member: target = leader path sampled at `LeaderAlongPath + SlotOffset.along` plus lateral offset in the path frame, projected to the nearest valid navmesh poly (cached per segment).
3. Member issues a move intent toward its moving target with `FormationSlot` set; the Flecs locomotion system blends slot following with ORCA, so members do not walk a rigid grid.
4. Scan: each member's look intent uses its slot sector (`ScanSector` facing policy) plus points of interest along the route.
5. **Stretch monitor:** if any member deviates more than `MaxStretch × spacing`, the leader drops one gait level (or halts) until re-formed.
6. **Shape transition:** terrain class change (e.g. Open → Forest) or contact-likelihood change → HTN re-issues `SetFormation`; slots re-assigned with minimal movement (Hungarian matching on 8 slots).
7. **Halts:** at danger areas the formation halts, rear security turns around, point observes (see open-terrain crossing procedure).
8. **Contact:** formation `Dissolved`; members switch to combat options; job board takes over. After `Consolidate`, HTN may re-form.

### Slot assignment

- By role first (MG holder → Support slot, best scanner → Point), then by distance (min total displacement).
- After casualties: re-assign; if fewer members than slots, drop slots from the back (keep Point and Rear).

### Creatures (packs)

Pack arcs use the same machinery: slots defined relative to the alpha, with a **downwind bias** from the wind field and wider spacing; dissolve into encircle ring slots on attack.

## Interfaces

| Direction | Interface |
|---|---|
| In | HTN operator `SetFormation(shape)`; route path handle; terrain class; doctrine spacing |
| Out | Move intents with `FormationSlot`, look intents with slot sectors |
| Out | Squad facts: `FormationStretched`, `FormationHalted` |

## Parameters

| Parameter | Default | Range |
|---|---|---|
| Wedge spacing | 10 m | 6–15 |
| File spacing | 4 m | 3–6 |
| Column spacing | 7 m | 5–10 |
| MaxStretch | 2.0× | 1.5–3.0 |
| MinSpacing | 3 m | 2–5 |
| Shape re-evaluation | 1 Hz | 0.5–2 |
| Travelling overwatch gap | 70 m | 50–100 |

## Budgets

- Per squad ≤ 10 µs per AI tick (slot sampling, stretch check).
- Slot projection cached per path segment; no rays.

## Failure modes & fallbacks

| Failure | Fallback |
|---|---|
| Slot projection fails (no nav: cliff, water) | Member follows leader path directly with a time offset |
| Leader dies | Next in command becomes leader; slots re-assigned |
| Narrow passage | Temporary collapse to File, restore after passage |
| Member stuck | Stretch triggers halt; anomaly detector logs if > 10 s |

## Debugging

- Overlay: slots, slot targets, member positions, stretch indicator, scan sectors per slot.
- Squad panel: active shape, reason (terrain/threat), phase, re-assignment history.

## Tests & KPIs

- Terrain change triggers shape change within 2 s (scenario).
- No two members closer than `MinSpacing` while moving in formation for > 2 s (property).
- Stretch never exceeds `MaxStretch` for > 10 s without leader slowing.
- Rear slot always scans behind (look direction check).
- KPIs: average spacing per shape, halts per km, re-form time after contact.

## Modding

Formation shapes, roles, sectors and spacing are data (`FFormationDef`), overridable by doctrine and species. New shapes need no code.

## Open questions

- Should vehicles/convoys use formations (currently no vehicles)?
- Per-personality sloppiness (bandits keep worse spacing) as a noise parameter?

## See also

- [locomotion-and-avoidance.md](locomotion-and-avoidance.md)
- [intents-and-body-channels.md](intents-and-body-channels.md)
- [../06-spatial-reasoning/terrain-analysis.md](../06-spatial-reasoning/terrain-analysis.md)
