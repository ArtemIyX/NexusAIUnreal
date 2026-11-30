---
title: Domain — Platoon operations
status: draft
owner: AI team
last-updated: 2026-11-25
depends-on: [../squad-htn.md, fix-and-flank.md, defend.md, siege.md]
related-adrs: [adr-0003]
---

# Domain — Platoon operations

## Intent

Coordinate 2–4 squads (~20–30 agents) for faction offensives, raids, base defence, cordon-and-search, pursuit and relief. The platoon layer posts **squad-level jobs** and control measures (phase lines, boundaries, rally points); squads plan their own part with their own domains.

## World-state facts (platoon picture)

| Fact | Source | Threshold / use |
|---|---|---|
| `Objective` | Faction/A-Life goal | required |
| `SquadStrength[s]` | Squad reports (radio, delayed) | assignment |
| `SquadMorale[s]` | Reports | reserve commitment |
| `RadioAvailable[s]` | Inventory/role | without radio: independent |
| `EnemyStrengthEstimate` | Fused squad pictures | method choice |
| `FlankCorridorExists` | Wide `DeadGroundCorridor` (300–500 m) | PlatoonAttack |
| `PhaseLineReached[s]` | Squad reports | sync |
| `ObjectiveTaken` | Area control | consolidate |
| `EnemyReinforcing` | Intel/tracks | reserve/withdraw |

## Decomposition

```
PlatoonRoot
├─ PlatoonAttack(objective)   if ForceRatio ≥ 1.5 && FlankCorridorExists
│   → AssignSquads(Fix = A, Flank = B, Reserve = C)
│   → A: SquadJob SupportByFire(objective)
│   → B: SquadJob Flank(wide corridor)
│   → C: SquadJob Hold(rally point)
│   → WaitUntil(PhaseLine "B at Green")
│   → B: Assault ; A: ShiftFire / LiftFire
│   → CommitReserve(C) if B stalls || casualties > 30% || opportunity
│   → Consolidate (security sectors per squad), report
├─ PlatoonDefend(area)        → sectors per squad, mutual support between squads, reserve, outposts
├─ CordonAndSearch(area)      → cordon squads on exits, search squad sweeps (Search domain)
├─ Raid(target)               → assault + security + extraction, time-boxed, withdraw on timer
├─ Pursuit                    → lead squad follows, others parallel routes to cut off
└─ Relief(squad)              → move to squad in contact, take over fix role, free it to flank/withdraw
```

## Doctrine variants

| Doctrine | Variant |
|---|---|
| Military | All operations; strict phase lines; reserve commitment rules |
| Stalkers | Rare; loose coordination for base defence |
| Bandits | Raid only (time-boxed loot); no reserve |
| Zealots | Attack waves without reserve |
| Creature packs | Not used (very large hordes use migration A-Life events) |

## Jobs (squad-level)

| Job | Max | Squad scoring | Lease |
|---|---|---|---|
| `SupportByFire(objective)` | 1 squad | MG count, position | 60 s |
| `Flank(corridor)` | 1 squad | Mobility, strength, morale | 120 s |
| `Hold(area)` / `Reserve` | 1 squad | Strength | 120 s |
| `Cordon(exit)` | 1 per exit | Distance | 120 s |
| `Sweep(area)` | 1 | CQB strength | 120 s |
| `Relief(squad)` | 1 | Distance, strength | 90 s |

## TQS queries

| Query | Key tests (weight) |
|---|---|
| `DeadGroundCorridor(wide)` | Exposure ≤ 0.2 (filter), length 0.3, end angle 60–120° |
| `SupportByFirePosition(squad)` | LOS to objective, angle from flank route ≥ 60° |
| Control measures | Phase lines from corridor waypoints; boundaries between squad sectors |

## Hard rules

- No squad fires across another squad's maneuver lane (shared lane reservations).
- Reserve never committed piecemeal (whole squad).
- Without radio, squads act on last orders; no new orders reach them.

## Invariants and replan triggers

Triggers: squad lost or broken, radio lost, phase line timeout, objective taken, enemy reinforcement detected, faction goal changed.

## Failure handling

Phase line timeout → re-route flank or switch to Siege/CordonAndSearch. Platoon morale low → withdraw squads by bounds.

## Terrain notes

Open: wide flanks behind hills. Forest: shorter frontage, more squads in file. Villages: cordon + sweep by blocks. Industrial: elevated support positions.

## LOD

Away from the player, platoon ops run in far/very-far tiers (statistical combat with terrain modifiers); promotion mid-operation uses the "join in progress" rules.

## Example trace

```
t=0 Duty offensive: objective Factory ; ForceRatio 1.9 ; corridor 420 m → PlatoonAttack
t=180 PhaseLine Green (B) ; B assault ; A ShiftFire
t=260 B casualties 35% → CommitReserve(C)
```

## Tests

- Lane audit: no cross-squad friendly fire.
- Phase line sync success rate ≥ target on fixture terrains.
- Promotion mid-fight preserves squad roles and positions.

## KPIs

Operation success rate; reserve commitment timing; phase line delays; casualties by role.

## See also

`fix-and-flank.md`, `defend.md`, `siege.md`, `../../../09-alife-lod/tier-transitions.md`
