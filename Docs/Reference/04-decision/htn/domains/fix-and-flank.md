---
title: Domain — Fix and flank (base of fire + manoeuvre)
status: draft
owner: AI team
last-updated: 2026-11-25
depends-on: [../squad-htn.md, ../../../06-spatial-reasoning/tqs/query-catalogue.md]
related-adrs: [adr-0003]
---

# Domain — Fix and flank

## Intent

The core open-terrain tactic: a base of fire (BOF) fixes the enemy; a manoeuvre element moves through dead ground to a flank; then it assaults or engages from the flank while the BOF shifts and lifts fire.

## World-state facts

| Fact | Source | Threshold / use |
|---|---|---|
| `ForceRatio` | Sensors | ≥ 1.0 |
| `CoveredApproachExists` | `DeadGroundCorridor` | required |
| `CorridorExposure` | Route exposure | ≤ 0.25 |
| `FlankAngleAvailable` | `FlankAngle` test | 60–120° |
| `FireSuperiority` | Estimator | > 0.3 before maneuver moves |
| `RangeBand` | Sensors | Short–Medium |
| `SquadSize` | Members | ≥ 3 (2 → buddy variant) |
| `HaveMG`, `HaveDMR`, `HaveUGL` | Inventory | BOF composition |
| `EnemyRelocated` | Hypothesis shift | > 15 m → replan |

## Decomposition

```
FixAndFlank
├─ Standard   if SquadSize ≥ 4
│   → SplitElements(BOF = MG/DMR + 1, Maneuver = rest)
│   → BOF: SupportByFire(enemy cluster, sustained) at SupportByFirePosition
│   → WaitUntil(FireSuperiority > 0.3, 30 s)                    // never move before fixing
│   → Maneuver: MoveVia(DeadGroundCorridor → flank position, MinExposure)
│   → WaitUntil(Maneuver.InPosition || Maneuver.Compromised)
│   → BOF: ShiftFire(away from maneuver line)
│   → Maneuver: Assault (pairs bounding) | EngageFromFlank (if Assault ForceRatio < 1.5)
│   → BOF: LiftFire when maneuver within danger angle (≈ 15° of BOF line to target)
│   → Consolidate (security, reload, CasualtyCare, reorganize, report)
├─ Small      if SquadSize == 3   → BOF = 1, Maneuver = 2
├─ Buddy      if SquadSize == 2   → one fixes, one flanks short (≤ 50 m), no assault (engage from flank)
└─ Feint      if doctrine military && SquadSize ≥ 5 → small element noise/fire on opposite side first
```

## Doctrine variants

| Doctrine | Variant |
|---|---|
| Military | Standard + Feint; wait for superiority up to 30 s |
| Stalkers | Small/Standard; 20 s wait |
| Bandits | Shorter wait (10 s), often assault without full superiority (still obeys hard rule in viewshed) |
| Creature pack | `Encircle`: harassers front, flankers circle via low exposure, attack tokens rotate |

## Jobs

| Job | Max | Claimant scoring | Lease |
|---|---|---|---|
| `SupportByFire` | BOF size | MG 1.0, DMR 0.8, ammo, position | 10 s |
| `Move(corridor wp)` | maneuver size | Maneuver role, health, CQB weapon | 10 s |
| `Bound(assault)` | 1 per point | Maneuver | 6 s |
| `Security(sector)` | 1 each | Consolidate | 15 s |
| `CasualtyCare` | 1 | Not BOF | 8 s |

## TQS queries

| Query | Key tests (weight) |
|---|---|
| `SupportByFirePosition` | LOS to cluster (filter), cover 1.0, angle from maneuver route ≥ 60° (filter), range in band 0.6 |
| `DeadGroundCorridor` | InEnemyViewshed per waypoint ≤ 0.2 (filter), length 0.4, end FlankAngle 60–120° (filter) |
| `FlankPosition` | LOS to cluster flank, cover 0.8, angle 1.0 |
| `FindNextBoundPoint` | as in bounding domain |

## Hard rules

- BOF **never fires into an active maneuver lane** (lane reservations updated by Shift/Lift).
- Maneuver doesn't leave dead ground in contact without superiority or smoke.
- Assault requires ForceRatio at contact point ≥ 1.5 or enemy suppressed.

## Invariants and replan triggers

Invariants: `EnemyKnown`, BOF alive ≥ 1. Triggers: maneuver compromised (taking fire in corridor) → ground, replan (new corridor/swap roles/break contact); superiority lost; enemy relocated > 15 m; casualties ≥ doctrine.

## Failure handling

No corridor → `BoundingAdvance` or `HoldAndFight`. Stalemate timer escalates. Losses → `BreakContact`.

## Terrain notes

Open/hills: wide corridors behind crests. Forest: short flanks, sound discipline matters. Villages: flank through back gardens/buildings. Industrial: containers/pipes as corridors; elevated BOF on catwalks.

## Example trace

```
t=0 FixAndFlank ✓ ; BOF={Second(PKM), Rear} at ditch (angle 74°)
t=11 FireSuperiority 0.41 → maneuver moves via hedge corridor (exposure 0.14)
t=58 InPosition ; ShiftFire ; t=63 Assault ; t=66 LiftFire (angle 13°)
```

## Tests

- Flank angle 60–120° in ≥ 90% of seeds on fixture terrains.
- Lane audit: zero BOF rounds inside maneuver lane.
- Scenario: maneuver compromised → replan within 2 s.

## KPIs

Fights decided by flank vs frontal; maneuver casualties; time from contact to flank; lane violations (must be 0).

## Hand-offs to other domains

| Situation | Next domain |
|---|---|
| Enemy retreats into building | `ClearBuilding` / `Siege` |
| Enemy breaks contact and is lost | `Search` |
| Enemy surrenders | Captive handling (psychology) |
| Losses ≥ doctrine | `BreakContact` |

## See also

`bounding-overwatch.md`, `break-contact.md`, `platoon.md`
