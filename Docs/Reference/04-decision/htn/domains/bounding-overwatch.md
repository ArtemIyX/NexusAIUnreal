---
title: Domain — Bounding overwatch and movement to contact
status: draft
owner: AI team
last-updated: 2026-11-25
depends-on: [../squad-htn.md, ../../../06-spatial-reasoning/path-cost-profiles.md]
related-adrs: [adr-0003]
---

# Domain — Bounding overwatch and movement to contact

## Intent

Move the squad toward an objective or enemy with the right security level for the contact likelihood, advance under fire using alternating bounds, and cross danger areas safely.

## World-state facts

| Fact | Source | Threshold / use |
|---|---|---|
| `ContactLikelihood` | Danger maps, intel, recent sounds, episodes | Low < 0.3, Medium 0.3–0.6, High > 0.6 |
| `ContactState` | Tactical picture | in contact → bounding only |
| `FireSuperiority` | Estimator | > 0.3 to bound in contact |
| `RangeBand` | Sensors | stop advancing at desired band |
| `DangerAreaAhead` | Route vs danger-area tags | `CrossDangerArea` |
| `HaveSmoke` | Inventory | SmokeCross |
| `Night`, `Fog` | Ambient | WaitForCover |
| `TerrainClass` | Tile tags | formation choice |
| `SquadSize` | Members | 2–3 → buddy bounds |

## Decomposition

```
MoveToObjective(route)
├─ Travelling          if ContactLikelihood < 0.3   → SetFormation(column/file), MoveElement(all, Normal)
├─ TravellingOverwatch if 0.3–0.6                   → lead team ahead, trail 50–100 m overwatching
└─ BoundingOverwatch   if > 0.6 || (InContact && FireSuperiority > 0.3)
     → AssignRole(A, Overwatch) → SetSector(A, threat)
     → MoveElement(B, FindNextBoundPoint, Sneak|Run)
     → WaitUntil(B.Arrived || UnderFire, 25 s)
     → swap A/B → repeat until RangeBand ≤ doctrine band || objective reached

CrossDangerArea(area)
├─ BypassIfCheap     if detour cost < 1.5 × direct
├─ ObserveThenCross  (default) → halt at edge, Observe 20–60 s, overwatch, cross by pairs fast
├─ SmokeCross        if InContact && HaveSmoke → SmokeScreen(wind-aware) + Suppress + cross
└─ WaitForCover      if night within 15 min || fog forecast → hold concealed

Buddy bounds (2–3 members): one covers, one rushes 3–5 s, drop and roll, swap.
```

## Doctrine variants

| Doctrine | Variant |
|---|---|
| Military | All three formations; observation halts 30–60 s; strict crossings |
| Stalkers | Travelling/TravellingOverwatch; halts 15–30 s |
| Bandits | Travelling mostly; bounding only in contact |
| Creature pack | `PackTravel` (loose file), `StalkApproach` (downwind, low exposure) instead of bounding |

## Jobs

| Job | Max | Claimant scoring | Lease |
|---|---|---|---|
| `Overwatch(sector)` | per element | Weapon range, position, not moving | bound duration |
| `Bound(point)` | 1 per point | Element member, distance | 8 s |
| `SmokeScreen` | 1 | Has smoke, position upwind | 6 s |
| `Suppress` | 1–2 | MG, ammo | 8 s |

## TQS queries

| Query | Key tests (weight) |
|---|---|
| `FindNextBoundPoint` | InEnemyViewshed (filter ≤ 0.3 unless smoke), cover 1.0, progress toward objective 0.8, DistinctSpaced(3 m) |
| `CoveredLine` / `TreeLineEdge` | concealment 1.0, direction alignment 0.6 |
| `SmokeScreenPlacement` | Wind: release upwind of route so smoke drifts between enemy and route (filter), timing 0.5 |

## Hard rules

- **No element crosses open ground inside the enemy viewshed while in contact without smoke or fire superiority** (`MoveElement` rejects).
- No skylining when stationary (`SkylineSilhouette` filter on halt points).
- Individual bounds ≤ 5 s exposed.

## Invariants and replan triggers

Invariant for bounding: `FireSuperiority > 0.3 || ElementInDeadGround`. Triggers: contact (→ Combat root), superiority lost mid-bound (bounding element goes to ground), route blocked by hazard, objective changed.

## Failure handling

Bound timeout → element holds, replan. No bound point → smoke or alternate route or hold.

## Terrain notes

Open/hills: military crest halts, dead-ground corridors. Forest: tighter file, more listening halts, short bounds. Villages: wall/fence lines, street = danger area. Swamp/water: never cross water in contact; boardwalks = danger areas.

## Example trace

```
t=0 ContactLikelihood 0.7 (danger map + gunfire heard 400 m) → BoundingOverwatch
t=14 B bound to hedge (exposure 0.12) ; A overwatch sector NE
t=29 swap ; t=31 UnderFire → B goes to ground ; replan → Combat root
```

## Tests

- Property: invariant hard rule holds across seeds and terrains.
- Scenario: danger area → observation halt precedes crossing (military).
- Scenario: smoke placed upwind such that cloud covers route within 6 s.

## KPIs

Time exposed in open per member; crossings with smoke vs without; contact distance distribution.

## Hand-offs to other domains

| Situation | Next domain |
|---|---|
| Contact at Short/Medium with corridor | `FixAndFlank` |
| Contact at Long with precise fire | `CounterSniper` |
| Enemy in building at objective | `ClearBuilding` / `Siege` |
| Losing fire fight | `BreakContact` |
| Objective reached | `Defend` / mission step |

## See also

`fix-and-flank.md`, `../../../07-combat/` (open-terrain tactics)
