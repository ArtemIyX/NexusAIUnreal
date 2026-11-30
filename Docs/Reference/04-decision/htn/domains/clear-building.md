---
title: Domain — ClearBuilding
status: draft
owner: AI team
last-updated: 2026-11-25
depends-on: [../squad-htn.md, ../operators.md, ../../../06-spatial-reasoning/cqb-room-portal-graph.md]
related-adrs: [adr-0003]
---

# Domain — ClearBuilding

## Intent

Assault and clear a building room by room when the enemy is believed inside and entrances are not known killing zones. Full walkthrough: `18-walkthroughs/clear-building.md`.

## World-state facts

| Fact | Source | Threshold / use |
|---|---|---|
| `EnemyInBuilding` | ≥ 60% particle mass inside building rooms | required (invariant) |
| `ForceRatio` | Sensors | ≥ 2 to choose; < 1.2 mid-plan → replan |
| `BuildingSize` | Room graph | Small (≤ 6 rooms) / Medium (≤ 15); Large → platoon |
| `HaveFlashbang`, `HaveGrenades`, `HaveSmoke` | Inventory snapshot | Standard method needs one of flash/frag |
| `DangerAtEntrances` | Danger map per portal | ≤ 0.5 (else `Siege`) |
| `EnemyUnaware` | KnownToEnemy | Quiet method |
| `RoomWeight[r]` | Particle weight per room | room order, grenade decisions |
| `RoomBeyondUnknown` | First room after entry not observed | flashbang choice |
| `EntryElementSize` | Members with Entry role alive | ≥ 2 (invariant) |
| `LandingWeight` | Particle weight on stair landing | > 0.4 → grenade stairs |
| `CiviliansPossible` | Neutral tracks inside | disables frag breach |

## Decomposition

```
ClearBuilding(B)
├─ Standard   if (HaveFlashbang || HaveGrenades) && !EnemyUnaware
│   → SplitElements(Entry = best 2 CQB, Support = MG/DMR, Security = 1)
│   → SetupCordon(B)                  // Security: Overwatch(exits, windows)
│   → SuppressThreatWindow(B)         // Support: Suppress(believed window), ≤ 1 belt, 6 s
│   → ApproachBuilding(B, Entry)      // BoundingOverwatch via dead ground, MinExposure
│   → SelectEntry(B)
│   → StackUp(Entry, entry)           // stack positions + door link reservation, quiet comms
│   → Breach(entry)
│   │   ├─ FlashbangEntry  if HaveFlashbang && RoomBeyondUnknown && !CiviliansPossible
│   │   ├─ GrenadeEntry    if HaveGrenades && RoomWeight[first] > 0.5 && !CiviliansPossible
│   │   ├─ QuietEntry      if EnemyUnaware
│   │   └─ KickEntry       (fallback)
│   → ClearRooms(B, entry)
│       ├─ NextRoom   if UnclearedReachable → PickNextRoom → ClearRoom(r) → MarkCleared(r) → ClearRooms
│       ├─ Stairs     if NextIsStairs
│       │     ├─ GrenadeStairs if HaveGrenades && LandingWeight > 0.4 && !TeammatesAbove
│       │     └─ CoveredClimb  → HoldAngle(landing doors) alternating, climb in pairs
│       └─ Done       → Search(B) or Exit
├─ Quiet      if EnemyUnaware && !UnderFire  → no suppression, QuietEntry, slow slicing
└─ Hasty      if RangeBand == CQB && ForceRatio >= 3   → skip cordon, immediate entry (bandit/zealot)

ClearRoom(r): PostJob(EnterRoom(First)), PostJob(EnterRoom(Second))
   First: SlicePie(door) → Enter(dominate corner) → ScanSector(room POIs) → Callout(Clear|Contact)
   Second: enter 1 s later, opposite corner, cover adjacent doors
PickNextRoom: BFS from entry; score = 0.5·RoomWeight + 0.3·ChokepointValue + 0.2·(1 − distance); never leave uncleared room behind without HoldAngle job
```

## Doctrine variants

| Doctrine | Variant |
|---|---|
| Military | Standard with cordon and suppression; flashbang preferred; quiet comms |
| Stalkers | Standard without suppression if no MG; KickEntry common |
| Bandits | `Hasty` weight 1.4; grenade entry preferred; no cordon below 4 members |
| Zealots | `Hasty`, never `Siege` fallback |
| Creature pack | Not used; packs use `SiegeExit` (wait at exits) or enter if species fits doors |

## Jobs

| Job | Max | Claimant scoring | Lease |
|---|---|---|---|
| `Overwatch(exits)` | 1 | Scoped weapon 1.0, Security role, distance | 15 s |
| `Suppress(window)` | 1 | MG 1.0 / rifle 0.5, ammo, low mobility (wounded OK) | 8 s |
| `Move(approach point)` | entry size | Entry role | 10 s |
| `ThrowFlashbang` / `ThrowGrenade` | 1 | Has item, stack slot 1, skill | 5 s |
| `EnterRoom(First)` / `(Second)` | 1 each | CQB weapon, health, bravery, stack order | 6 s |
| `HoldAngle(doors)` | 1 | Not entering next, position | 20 s |
| `JoinEntry` | 1 | Support element, distance | 10 s |
| `CasualtyCare` | 1 | Not entering | 8 s |

## TQS queries

| Query | Key tests (weight) |
|---|---|
| `FindOverwatch(exits)` | LOS to exits (filter), CoversFrom(hypotheses) 1.0, distance 60–120 m 0.5, skyline avoid 0.6 |
| `FindFiringPosition(window)` | LOS to window (filter), cover 0.8, distance 0.4 |
| `FindApproachPoint` | InEnemyViewshed (filter < 0.2), PathExposure 0.8, near entry 0.6; DistinctSpaced(2, 3 m) |
| `SelectEntry` | Exposure to hypotheses 1.0, distance 0.5, door state 0.3, danger memory 0.8 (avoid) |
| `StackPositions(door)` | Hinge side 0.7, wall contact (filter), DistinctSpaced(0.8 m) |
| `GrenadeArc` | Sweep clear (filter), lands in room 1.0, bounce-back risk (filter) |

## Hard rules

- No frag breach if `CiviliansPossible` or teammates beyond the portal.
- Hands restored before entry (`EnsureHands(Primary)` inserted after throws).
- Door link reservation: one agent in a doorway at a time.
- Quiet comms during stack-up (callout loudness ≤ 60 dB).

## Invariants and replan triggers

Invariants: `EnemyInBuilding`, `EntryElementSize >= 2`. Triggers: member down at a portal (danger ↑ → `Siege` may win), enemy seen leaving (→ `Search`/pursue), entry blocked (fire, locked) → `SelectEntry` again, contact inside (sub-plan `Engage` within room).

## Failure handling

Breach fails → KickEntry or alternate entry. Entry element < 2 → `JoinEntry` or switch to `Siege`. Stairs held by enemy and no grenades → hold base of stairs, request support.

## Terrain notes

Villages: approach along walls/fences; street crossing uses `CrossDangerArea`. Industrial: catwalk portals count as stairs. Labs/tunnels: no external cordon; Security holds the entry corridor.

## Example trace

```
t=32.1 StackUp done; Breach: FlashbangEntry ✓(Flash=1, RoomBeyondUnknown=1) score 0.70; GrenadeEntry ✗(RoomWeight[H]=0.15)
t=33.0 Job ThrowFlashbang → Point (0.82) | Lead (0.41)
t=36.4 ClearRoom(H) → Clear; MarkCleared(H) particles H×0.02
t=47.2 PickNextRoom: Stairs (landing 0.55, choke 0.9) > K (0.08) ; HoldAngle(K,LR) → Lead
```

## Tests

- Golden: farmhouse fixture (U1 0.7) → entry D2, FlashbangEntry, stairs before kitchen with HoldAngle.
- Scenario: two deaths at doorway → no third entry; `Siege` chosen.
- Property: ≤ 1 claimant for throw jobs; hands Primary within 1.5 s after throw.
- Scenario: civilians flagged → no frag breach.

## KPIs

Entry casualties per clear; time to clear per room; breach method distribution; danger-at-entrance switch rate.

## See also

`siege.md`, `search.md`, `../../../18-walkthroughs/clear-building.md`
