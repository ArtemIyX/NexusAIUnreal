---
title: Domain — Counter-sniper
status: draft
owner: AI team
last-updated: 2026-11-25
depends-on: [../squad-htn.md, ../../../02-perception/sound-localization-error.md]
related-adrs: [adr-0003]
---

# Domain — Counter-sniper

## Intent

React to precise long-range fire (≥ 200–300 m) according to the "avoid long range" doctrine: vanish, locate, then counter-snipe, close via dead ground, smoke and withdraw, or break contact and report. Riflemen never trade shots at long range.

## World-state facts

| Fact | Source | Threshold / use |
|---|---|---|
| `EnemyPosture == Sniping` | Classifier: single precise shots, long crack-thump gap | required |
| `RangeBand == Long` | Distance estimate | > 200 m |
| `SniperConfidence` | Triangulated track σ | σ < 15 m → locatable |
| `HaveDMR` | Inventory | CounterSnipe |
| `HaveSmoke` | Inventory | SmokeAndWithdraw |
| `CorridorTo150m` | `DeadGroundCorridor` to within 150 m | CloseViaDeadGround |
| `MissionCritical` | Objective importance | raises Close weight |
| `Casualties` | Engagement | ↑ BreakContact |

## Decomposition

```
CounterSniper
→ ImmediateConceal: every member breaks LOS (reflex cover away from crack-thump bearing), prone in dead ground
→ Locate: Spot jobs (1–2); crack-thump triangulation in squad picture; glint/muzzle flash percepts
→ choose (utility × doctrine), re-evaluated every 10 s:
   ├─ CounterSnipe       if HaveDMR && SniperConfidence σ < 15 m
   │     → DMR relocates to concealed alternate position (never where seen) → engage; spotter assists
   ├─ CloseViaDeadGround if CorridorTo150m && (MissionCritical || aggressive doctrine)
   │     → maneuver element long patient flank; others stay hidden; then FixAndFlank at medium range
   ├─ SmokeAndWithdraw   if HaveSmoke → SmokeScreen on bearing → PeelBack out of sightline
   └─ BreakContact       (default) → withdraw; report "sniper at X" → faction intel → danger map
```

## Doctrine variants

| Doctrine | Variant |
|---|---|
| Military | Locate always; CounterSnipe with DMR; Close if mission critical |
| Stalkers | SmokeAndWithdraw / BreakContact preferred |
| Bandits | BreakContact quickly; report rumour |
| Creature pack | Not applicable (creatures flee gunfire source or ignore by species) |

## Jobs

| Job | Max | Claimant scoring | Lease |
|---|---|---|---|
| `Spot(bearing)` | 2 | Binoculars/scope, concealment | 20 s |
| `CounterSnipe` | 1 | DMR holder, skill | 30 s |
| `Move(corridor)` | maneuver | Mobility, health | 15 s |
| `SmokeScreen` | 1 | Has smoke, upwind | 6 s |

## TQS queries

| Query | Key tests (weight) |
|---|---|
| `FindConcealedFiringPosition` | LOS to sniper hypothesis (filter), concealment 1.0, distance from spotted position ≥ 20 m (filter), skyline avoid 0.8 |
| `DeadGroundCorridor` | InEnemyViewshed ≤ 0.1 (filter, stricter), end within 150 m |
| `SmokeScreenPlacement` | Between bearing and withdrawal route given wind |

## Hard rules

- **No rifleman fires beyond doctrine range** (constraint in engagement decision).
- DMR never fires from the position where it was spotted.
- No movement across sniper's viewshed without smoke.

## Invariants and replan triggers

Invariant: `EnemyPosture == Sniping` recently. Triggers: sniper relocates, member hit, sniper silent > 120 s (→ Search or resume), range drops to Medium (→ Combat root).

## Failure handling

Locate fails within 30 s → BreakContact. DMR hit → others hide, BreakContact.

## Terrain notes

Open/hills: dead ground behind crests is everything. Forest: snipers rare; sightlines short. Villages: rooftops/windows as sniper hypotheses. Industrial: high structures.

## Example trace

```
t=0 crack + thump Δ1.0 s → ~340 m ; Posture Sniping
t=0.3 all reflex cover ; t=4 triangulated σ 11 m (water tower)
t=5 HaveDMR → CounterSnipe: DMR relocates 32 m east (concealed) ; t=41 engages
```

## Tests

- Player sniping at 350 m: all members break LOS within ~3 s; no rifle rounds beyond doctrine range.
- DMR engage position ≠ spotted position (≥ 20 m).
- Report reaches faction intel only if a survivor returns.

## KPIs

Outcomes (hidden/flanked/countered/withdrew); casualties to snipers per encounter; time to conceal.

## Hand-offs to other domains

| Situation | Next domain |
|---|---|
| Maneuver reaches ≤ 150 m with sniper located | `FixAndFlank` |
| Sniper silent > 120 s | `Search` (cautious) or resume mission |
| Casualties ≥ doctrine | `BreakContact` |
| Sniper in building | `Siege` |
| Range drops to Medium | Root → `Combat` |

## See also

`break-contact.md`, `fix-and-flank.md`
