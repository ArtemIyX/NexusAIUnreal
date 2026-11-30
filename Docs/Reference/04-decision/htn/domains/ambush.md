---
title: Domain — Ambush
status: draft
owner: AI team
last-updated: 2026-11-25
depends-on: [../squad-htn.md, ../../../06-spatial-reasoning/tqs/query-catalogue.md]
related-adrs: [adr-0003]
---

# Domain — Ambush

## Intent

Destroy, capture or rob an enemy moving along a likely route by preparing a concealed kill zone at short–medium range. Used for open-terrain ambushes (roads, trails, tree lines), bandit hold-ups, reverse ambushes during pursuit, and pack hunting variants.

## World-state facts

| Fact | Source | Threshold / use |
|---|---|---|
| `EnemyUnaware` / `ExpectedTraffic` | Beliefs / A-Life intel / player route habits | required (one of) |
| `HaveAmbushPoint` | TQS `AmbushSite` best score | ≥ 0.6 |
| `TimeToArrival` | Track velocity / route ETA | ≥ setup time (≈ 30–90 s) |
| `KnownToEnemy` | Estimate | < 0.2 (invariant) |
| `TargetStrength` | Estimated force | ForceRatio ≥ 1.2 to trigger |
| `TargetValue` | Perceived gear value (bandits) | RobberyAmbush |
| `SquadSize` | Members | L-shape needs ≥ 4 |
| `TerrainConcealment` | Foliage/cover along route side | site scoring |
| `Night` | Ambient | favours ambush, light discipline |

## Decomposition

```
Ambush(route segment)
├─ LShapedAmbush  if SquadSize ≥ 4 && site allows enfilade
├─ LinearAmbush   if route straight && concealment on one side
├─ RobberyAmbush  if doctrine robs && TargetValue high && target weak (≤ 2 or wounded)
└─ PursuitAmbush  if we are being pursued (from BreakContact) → ambush on own back-trail
common:
→ SelectKillZone (TQS AmbushSite)
→ SetRallyPoint (behind dead ground, withdrawal route)
→ SplitElements(AssaultLine, SupportFlank, Security×2 ends)
→ MoveElement(concealed approach, Sneak) → HoldPosition(prone/concealed), light discipline
→ WaitUntil(TargetInKillZone || EarlyDetection || Timeout)          // patience: long (doctrine)
→ Trigger:
     kill: leader opens fire → all fire within 0.5 s (signal = leader's shot)
     robbery: IssueCommand("Drop your stuff!") with all weapons aimed (compliance system)
→ After: Assault (enemy broken) | Withdraw (PeelBack → rally) | Loot (greed-weighted, security posted)
```

## Doctrine variants

| Doctrine | Variant |
|---|---|
| Military | L-shaped, strict trigger discipline, withdraw after 30–60 s |
| Stalkers | Linear; let strong groups pass |
| Bandits | RobberyAmbush weight 1.5; toll-like hold-ups; loot greedily |
| Zealots | Linear, no withdrawal; assault after volley |
| Creature pack | `PackAmbush`: stalk downwind, encircle, rush when prey isolated; trigger = alpha lunge |

## Jobs

| Job | Max | Claimant scoring | Lease |
|---|---|---|---|
| `HoldPosition(ambush slot)` | 1 each | Weapon fit for slot (MG → support), concealment | ambush duration |
| `Security(end_i)` | 1 each | Mobility, radio | ambush duration |
| `Support(enfilade)` | 1 | MG/DMR 1.0 | ambush duration |
| `Trigger` | 1 | Leader | — |
| `Loot(body)` | 1 per body | Greed, distance, not on security | 20 s |

## TQS queries

| Query | Key tests (weight) |
|---|---|
| `AmbushSite` | Concealment 1.0, kill-zone range 30–100 m Bell 0.8, enfilade 0.7, withdrawal route exposure 0.8 (avoid), distance from POIs 0.3 |
| `AmbushSlots` | DistinctSpaced(4 m), LOS to kill zone (filter), concealment 1.0 |
| `SetRallyPoint` | Dead ground relative to kill zone (filter), distance 50–150 m |

## Hard rules

- Never trigger with a friendly or neutral in the kill zone (lane check).
- Never trigger if `TargetStrength` gives ForceRatio < 1.2 (let it pass).
- Light and noise discipline while waiting (no flashlights, no smoking).

## Invariants and replan triggers

Invariant: `KnownToEnemy < 0.2` until trigger. Triggers: early detection (trigger early if target in partial kill zone, else withdraw), target stronger than expected, timeout, target changed route.

## Failure handling

Security detects flanking → withdraw to rally. Target doesn't come → resume patrol, mark site for future.

## Terrain notes

Open: tree lines and ditches parallel to roads. Forest: short kill zones (15–40 m). Villages: windows overlooking streets. Swamp: boardwalks as channelled kill zones.

## Example trace

```
t=0 intel: player route edge #812 used 6× at dawn → AmbushSite score 0.78 (tree line, 60 m)
t=45 slots taken, Security both ends ; WaitUntil(TargetInKillZone, 20 min)
t=612 player enters zone ; Leader fires ; volley Δt 0.31 s
```

## Tests

- Golden: road + tree line fixture → LinearAmbush with slots on the tree line.
- Scenario: first volley by all members within 0.5 s of trigger.
- Scenario: strong convoy → let pass.
- Learning: frequent player route → ambush on that edge (bounded hook).

## KPIs

Ambush success rate; early-detection rate; robbery compliance rate; average wait time.

## Hand-offs to other domains

| Situation | Next domain |
|---|---|
| Target broken / surrendering | Assault → captive handling (morale) |
| Target fights back, ForceRatio drops < 1 | `BreakContact` |
| Target retreats into building | `Siege` / `ClearBuilding` |
| Target escapes out of sight | `Search` |
| Ambush timeout | Root → `Peaceful` (resume patrol/route) |

## See also

`break-contact.md`, `../../../03-memory-beliefs/` (route habits)
