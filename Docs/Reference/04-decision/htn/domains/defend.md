---
title: Domain — Defend / hold
status: draft
owner: AI team
last-updated: 2026-11-25
depends-on: [../squad-htn.md, ../../../06-spatial-reasoning/tactical-data-generation.md]
related-adrs: [adr-0003]
---

# Domain — Defend / hold

## Intent

Hold an area or position: mutually supporting positions, sectors of fire, MG enfilade, reverse-slope defence against long range, alternate positions, early warning. Used for base defence, checkpoint defence, rally-point defence and holding during platoon operations.

## World-state facts

| Fact | Source | Threshold / use |
|---|---|---|
| `HoldingPosition` / mission `HoldArea` | Platoon/faction/duty | required |
| `EnemyApproaching` / `ThreatExpected` | Tracks, intel | activates combat posture |
| `CrestAvailable` | Terrain features | ReverseSlope |
| `LongSightlinesToThreat` | Viewshed | ReverseSlope preferred |
| `StrongpointAvailable` | Buildings/walls | Strongpoint |
| `SquadSize` | Members | sector count |
| `HaveMG` | Inventory | enfilade |
| `KnownToEnemy[position]` | Estimate | > 0.6 → relocate |
| `Breached` | Enemy inside perimeter | → BreakContact / counterattack |

## Decomposition

```
Defend(area)
├─ ReverseSlope      if CrestAvailable && LongSightlinesToThreat
│    → positions behind crest; OP on military crest; engage when enemy crests (short range)
├─ Strongpoint       if StrongpointAvailable
│    → occupy rooms with overlapping sectors; MG on flank window; block/watch entrances
├─ Perimeter         if base defence (POI) → posts from duty roster + reaction element
└─ Linear            (fallback) → positions along covered line
common:
→ AssignPositions (TQS MutualSupportPositions)
→ SetSector per member; MG → EnfiladeSector
→ PostJob(EarlyWarning OP) with withdrawal route
→ Hold loop: Observe; alternate positions after N bursts (shoot and move); reload rotation
→ OnBreach → CounterAttack (doctrine military, ForceRatio local ≥ 1.5) | BreakContact to rally
```

## Doctrine variants

| Doctrine | Variant |
|---|---|
| Military | ReverseSlope/Strongpoint, counterattack on breach, reserve element |
| Stalkers | Strongpoint in buildings; break contact if overwhelmed |
| Bandits | Linear behind cover; break early |
| Zealots | Hold to the end; no BreakContact |
| Creature pack | `DefendLair`: territorial displays at boundary, charge intruders, don't pursue beyond territory |

## Jobs

| Job | Max | Claimant scoring | Lease |
|---|---|---|---|
| `HoldPosition(slot)` | 1 each | Weapon fit (MG → enfilade), health | 30 s |
| `Security(sector)` | 1 each | Position | 30 s |
| `EarlyWarning(OP)` | 1 | Mobility, binoculars, radio | 60 s |
| `ReserveHold` | 1–2 | Healthy, CQB | 60 s |
| `CounterAttack` | reserve | Reserve | 15 s |

## TQS queries

| Query | Key tests (weight) |
|---|---|
| `MutualSupportPositions` | Each covered by ≥ 1 other (filter), cover 1.0, sector coverage 0.8, DistinctSpaced(5 m) |
| `ReverseSlopePositions` | Not visible from beyond crest (filter), field of fire to crest line 1.0 |
| `MilitaryCrest` | Observation 1.0, skyline (filter) |
| `EnfiladeSector` | Angle along approach line 1.0, MG range 0.6 |

## Hard rules

- No member exposed above the crest against long-range threats.
- Every position mutually supported (validator at assignment; fallback reduces sectors).
- Relocate after `KnownToEnemy` > 0.6 (shoot and move).

## Invariants and replan triggers

Invariant: hold mission active. Triggers: flanking detected on a sector, position lost, casualties, breach, stalemate (counterattack option), reinforcements.

## Failure handling

Positions exposed → alternates. OP lost → shrink perimeter. Overwhelmed → BreakContact (unless fanatic).

## Terrain notes

Open/hills: reverse slope. Forest: short sectors, listening posts. Villages: strongpoints + street enfilade. Industrial: elevated MG on catwalk, containers as positions.

## Example trace

```
t=0 HoldArea(checkpoint) ; Strongpoint ✓ (2 buildings) ; MG → enfilade along road (angle 12°)
t=240 OP reports 6 contacts ; ReserveHold ready
t=310 breach east wall ; local ForceRatio 1.8 → CounterAttack
```

## Tests

- Every position covered by ≥ 1 other (mutual support check).
- Against long-range fire: no member above crest.
- Breach → counterattack only if local ForceRatio ≥ 1.5.

## KPIs

Hold duration; defender casualties vs attacker; relocation frequency; OP warning lead time.

## Hand-offs to other domains

| Situation | Next domain |
|---|---|
| Attackers withdraw | `Search` (limited radius) or resume hold |
| Breach with local advantage | CounterAttack sub-plan → `FixAndFlank` locally |
| Overwhelmed | `BreakContact` |
| Sniper harassment | `CounterSniper` while keeping positions |

## See also

`break-contact.md`, `platoon.md`
