---
title: Domain — Siege
status: draft
owner: AI team
last-updated: 2026-11-25
depends-on: [../squad-htn.md, clear-building.md]
related-adrs: [adr-0003]
---

# Domain — Siege

## Intent

Contain an enemy inside a building or strongpoint without walking into killing zones: cordon the exits, attack from outside, wait, escalate, call support. Chosen when entrances are dangerous, the enemy camps, or after a failed entry. This is the anti-funnel behaviour.

## World-state facts

| Fact | Source | Threshold / use |
|---|---|---|
| `EnemyInBuilding` | Particle mass in building | ≥ 60% (invariant) |
| `DangerAtEntrances` | Danger map at portals | > 0.5 selects Siege |
| `PlayerProfile.Camper` | Learning | > 0.6 adds +0.2 score |
| `EntryFailed` | ClearBuilding failure memory | true selects Siege |
| `ExitCount`, `ExitWeight[e]` | Room graph + particle exit flow | cordon allocation |
| `SquadSize` | Members alive | ≥ 2 |
| `HaveGrenades`, `HaveMolotov`, `HaveSmoke` | Inventory | escalation options |
| `PenetrableWalls` | Physics port material stack | fire-into-building option |
| `Stalemate` | Time since last change | escalation timer |
| `SupportAvailable` | Faction/platoon | `RequestSupport` |

## Decomposition

```
Siege(B)
→ SplitElements(Cordon = all but 1–2, Pressure = 1–2)
→ SetupCordon(B)      // Overwatch per exit group, highest ExitWeight first, mutual support
→ Escalate (loop; each pass picks one method, re-evaluated every 10–20 s)
   ├─ GrenadeThroughWindow  if HaveGrenades && GrenadeArc(exterior) ok && TargetRoomWeight > 0.4
   ├─ MolotovFlush           if HaveMolotov && flammable interior && doctrine allows
   ├─ FireIntoBuilding       if PenetrableWalls && track σ < 2 m && skill ≥ veteran
   ├─ SmokeReposition        if HaveSmoke && cordon gap → smoke + move to cover gap
   ├─ RequestSupport         if Stalemate > doctrine.StalemateSec && SupportAvailable
   ├─ CallOut / Demand       if doctrine accepts surrender → IssueCommand("Come out!")
   └─ Wait                   → Observe + Listen; hypotheses update from sounds/negative evidence
→ OnEnemyExit   → engage from prepared angles (HoldAngle jobs already in place)
→ OnSupport     → hand over to ClearBuilding (ForceRatio ≥ 2) or platoon CordonAndSearch
→ OnTimeout     → BreakContact (doctrine) or keep minimal watch + report
```

## Doctrine variants

| Doctrine | Variant |
|---|---|
| Military | Full cordon; demand surrender; request support after 3 min |
| Stalkers | Partial cordon; grenades; give up after 4 min |
| Bandits | Molotov flush preferred; impatient timer (90 s) → loot elsewhere or leave |
| Zealots | Siege weight 0.5; short escalation then assault |
| Creature pack (`SiegeExit`) | Wait at exits in encircle slots; howl calls; leave when hunger < fear |

## Jobs

| Job | Max | Claimant scoring | Lease |
|---|---|---|---|
| `Overwatch(exit_i)` | 1 each | LOS to exit, cover, distance, scoped | 20 s |
| `ThrowGrenade(window)` | 1 | Has grenade, arc available from position | 6 s |
| `Suppress(window)` | 1 | MG/rifle, ammo | 8 s |
| `FireInto(wall)` | 1 | Penetrating caliber, skill | 6 s |
| `Observe(building)` | 1 | Binoculars, position | 30 s |

## TQS queries

| Query | Key tests (weight) |
|---|---|
| `FindOverwatch(exits)` | LOS to exit (filter), CoversFrom(windows) 1.0, mutual support 0.6 |
| `GrenadeArc(exterior)` | Sweep (filter), lands in target room 1.0, thrower exposure 0.8 (avoid) |
| `PenetrableLine` | Material loss < ammo capability (filter), track σ (filter) |

## Hard rules

- **No path through a portal with danger > 0.5** (path cost blocked for this squad).
- Grenade/molotov never if friendlies or civilians believed inside.
- Stalemate timer always escalates.

## Invariants and replan triggers

Invariant: `EnemyInBuilding` (or recently). Triggers: enemy seen leaving; particle collapse outside (→ `Search`); reinforcements arrive (→ `ClearBuilding`); cordon member lost; surrender received.

## Failure handling

Too few members for all exits → cover top exits by `ExitWeight` and accept risk. Fire spreading toward cordon → relocate upwind.

## Terrain notes

Villages: use neighbouring buildings as overwatch. Open terrain lone house: reverse-slope cordon. Tunnels/labs: cordon = hold both tunnel ends.

## Example trace

```
t=52.0 Point KIA at landing → DangerAtEntrances(stairs)=0.9; replan
  ClearBuilding score 0.44 (commitment lost) ; Siege ✓ 0.81 → chosen
t=53.5 Cordon: Overwatch(D2) Second, Overwatch(W-windows) Rear ; Lead: RequestSupport queued
t=70.2 Escalate: GrenadeThroughWindow(U1) → Lead
```

## Tests

- Golden: two deaths at door → Siege with cordon on all exits sorted by weight.
- Property: no member path crosses a portal with danger > 0.5.
- Scenario: stalemate escalates within doctrine time; player exits by window → engaged from prepared angle.

## KPIs

Siege outcomes (enemy killed/escaped/surrendered/timeout); time to resolution; casualties during siege (should be low).

## Hand-offs to other domains

| Situation | Next domain |
|---|---|
| Reinforcements, ForceRatio ≥ 2, safe entrance found | `ClearBuilding` |
| Enemy escaped unseen | `Search` |
| Large building / multiple squads | `platoon.md` CordonAndSearch |

## See also

`clear-building.md`, `search.md`, `platoon.md`
