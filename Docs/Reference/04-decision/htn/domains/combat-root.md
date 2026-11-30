---
title: Domain — SquadRoot / Combat
status: draft
owner: AI team
last-updated: 2026-11-25
depends-on: [../squad-htn.md, ../operators.md, ../doctrine.md]
related-adrs: [adr-0003]
---

# Domain — SquadRoot / Combat

## Intent

Top-level squad domain. Every squad (human squads, creature packs, platoon-owned squads) plans from `SquadRoot`. It routes the group to the right sub-domain for the current situation: emergencies, combat, search, investigation or peaceful activity. It owns no tactics itself; it owns the **routing rules** and the **emergency jobs**.

## World-state facts

| Fact | Source | Threshold / use |
|---|---|---|
| `GrenadeNear` | Hazard tracks of members (Imminent) | any member → `HandleEmergency` |
| `MemberDown` | Member health / downed flag | true → `CasualtyCare` when not under heavy fire |
| `MemberGrabbed` | Grab state machine | true → `Rescue` (max 1) |
| `UnderHeavyFire` | Suppression avg > 0.6 or near-miss rate > 3/s | gates casualty care |
| `EnemyKnown` | Squad picture: ≥ 1 hostile track, confidence ≥ 0.4 | gates `Combat` |
| `EnemyUnaware` | `KnownToEnemy` < 0.2 for all hostile tracks | `Ambush` |
| `EnemyLost` | Primary track state Lost | `Search` if `TimeSinceContact` < 120 s (doctrine) |
| `Suspicious` | Suspicion tracks (Noticed stage) | `Investigate` |
| `EnemyInBuilding` | ≥ 60% particle mass in one building's rooms | `ClearBuilding` / `Siege` |
| `RangeBand` | Distance to main threat cluster | CQB < 25, Short 25–75, Medium 75–200, Long > 200 m |
| `EnemyPosture` | Classifier: Static / Moving / Flanking / Sniping | Sniping → `CounterSniper` |
| `ForceRatio` | Our strength / estimated enemy | thresholds per method |
| `FireSuperiority` | −1..+1 estimator | > 0.3 required to maneuver |
| `CoveredApproachExists` | TQS `DeadGroundCorridor` found | `FixAndFlank` |
| `Morale` (squad) | Morale model | < 0.3 → `BreakContact` |
| `Casualties` | Fraction lost this engagement | ≥ doctrine % → `BreakContact` |
| `DangerAtEntrances` | Danger map at building portals | > 0.5 → `Siege` |
| `PlayerProfile.*` | Learning hooks (bounded modifiers) | method score modifiers only |
| `HoldingPosition` | Current mission is hold/defend | `Defend` |

## Decomposition

```
SquadRoot
├─ HandleEmergency      if GrenadeNear || MemberGrabbed || (MemberDown && !UnderHeavyFire)
│   ├─ Scatter           if GrenadeNear   → (individual EscapeHazard is already running) PostJob none, WaitUntil(clear, 5 s)
│   ├─ RescueMember      if MemberGrabbed → PostJob(Rescue(member), max 1), Security(sector) for others
│   └─ CasualtyCare      if MemberDown    → PostJob(CasualtyCare(member), max 1), Security(sector)
├─ Combat               if EnemyKnown
│   ├─ BreakContact      if Morale < 0.3 || Casualties >= doctrine.BreakPct || ForceRatio < 0.7
│   ├─ CounterSniper     if EnemyPosture == Sniping && RangeBand == Long
│   ├─ Ambush            if EnemyUnaware && HaveAmbushPoint
│   ├─ Siege             if EnemyInBuilding && (DangerAtEntrances > 0.5 || PlayerProfile.Camper > 0.6)
│   ├─ ClearBuilding     if EnemyInBuilding && ForceRatio >= 2
│   ├─ AssaultImmediate  if RangeBand <= Short && ForceRatio > 1.5 && FireSuperiority > 0.3
│   ├─ FixAndFlank       if ForceRatio >= 1 && CoveredApproachExists
│   ├─ Defend            if HoldingPosition && EnemyApproaching
│   ├─ BoundingAdvance   if RangeBand >= Medium && FireSuperiority > 0.3
│   └─ HoldAndFight      (fallback) → GainFireSuperiority → re-evaluate
├─ Search               if EnemyLost && TimeSinceContact < doctrine.SearchTime
├─ Investigate          if Suspicious → Observe → MoveElement(pair, InvestigatePoint) with overwatch
└─ Peaceful             → MoveToObjective | DutyRoster | Activities | Travel (A-Life intent)
```

Selection: priority order as listed; among valid methods of equal priority, utility score × doctrine weight × learning modifiers, + commitment bonus (0.2) for the current method.

## Doctrine variants

| Doctrine | Differences |
|---|---|
| Military | Full list; `BreakContact` only at ≥ 50% casualties; `Search` 180 s |
| Stalkers | `BreakContact` at 35%; `Search` 90 s; `Ambush` weight 0.7 |
| Bandits | `BreakContact` at 25% or ForceRatio < 0.9; `Ambush` weight 1.3 (robbery variant); `Search` 60 s |
| Zealots | `BreakContact` disabled; `Siege` weight 0.5 (prefer assault) |
| Creature pack | Root uses pack sub-domains: `PackHunt`, `Flee`, `DefendLair`; `ClearBuilding`/`Siege` replaced by `SiegeExit` (wait outside) |

## Jobs

| Job | maxClaimants | Claimant scoring | Lease |
|---|---|---|---|
| `CasualtyCare(member)` | 1 | Medic role 1.0, has meds, distance (LinearInv 40 m), own safety | 8 s |
| `Rescue(member)` | 1 | Clear firing line to attacker, distance, weapon, bravery | 4 s |
| `Security(sector)` | 1 per sector | Not engaged, sector coverage from current position | 10 s |

## TQS queries

Root uses none directly. Emergency jobs use `FindRescueFiringPosition` (LOS to attacker, FF lane clear to grabbed teammate, weight 1.0; distance 0.6).

## Hard rules

- Emergency branch outranks every other branch (priority, not weight).
- `Rescue` fire must pass the friendly-fire lane check against the grabbed teammate.
- `HoldAndFight` and `Peaceful` must remain enabled in every doctrine (validator).

## Invariants and replan triggers

Triggers: new hostile track, casualty, leader killed, grenade callout, grab, method invalid, invariant break, member refusal (`LowCompliance`), periodic 3 s. Invariant of `Combat`: `EnemyKnown`.

## Failure handling

All branches end in a fallback. Planner over budget → keep current plan if still valid, else `HoldAndFight`.

## Terrain notes

Root is terrain-agnostic; `TerrainClass` affects sub-domain method scores (forest favours `AssaultImmediate`/`BreakContact` at short range; open favours `FixAndFlank`, `CounterSniper`).

## Example trace

```
t=12.4 replan(trigger=NewThreat)  facts: EnemyKnown=1 RangeBand=Medium ForceRatio=2.1 FireSup=-0.1 CoveredApproach=1
  Combat: BreakContact ✗(Morale 0.8) CounterSniper ✗(Posture Static) Ambush ✗(EnemyUnaware 0)
          Siege ✗(EnemyInBuilding 0) ClearBuilding ✗ AssaultImmediate ✗(RangeBand) 
          FixAndFlank ✓ score 0.74 → chosen  (BoundingAdvance ✗ FireSup -0.1)
```

## Tests

- Golden plans: one fixture per branch (12 fixtures) → expected method trace.
- Property: random world states always produce a plan within 256 steps.
- Scenario: grenade lands next to squad → no job other than emergency for 3 s.
- Scenario: member grabbed → exactly one `Rescue` claimant; its shots never cross the teammate.

## KPIs

Method distribution per faction; replans/min (< 6 typical); emergency response time; fallback usage rate (should be low).

## See also

`clear-building.md`, `siege.md`, `fix-and-flank.md`, `counter-sniper.md`, `break-contact.md`, `search.md`, `ambush.md`, `defend.md`, `bounding-overwatch.md`
