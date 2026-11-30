---
title: Domain — Search
status: draft
owner: AI team
last-updated: 2026-11-25
depends-on: [../squad-htn.md, ../../../03-memory-beliefs/navmesh-particle-filter.md]
related-adrs: [adr-0003, adr-0007]
---

# Domain — Search

## Intent

Find a lost enemy using the navmesh particle filter: search the high-probability areas, cover exits, use negative evidence, and give up gracefully. No "magnet to last known position".

## World-state facts

| Fact | Source | Threshold / use |
|---|---|---|
| `EnemyLost` | Primary track state Lost | required |
| `TimeSinceContact` | Track | < doctrine.SearchTime |
| `HypothesisModes` | Particle clustering (≤ 4 modes) | search targets |
| `ModeConcentration` | Weight of top mode | > 0.6 → CordonAndSweep |
| `ExitWeight[e]` | Particle flow toward area exits | cordon allocation |
| `TotalParticleWeight` | Filter | < 0.15 after reinjection → GiveUp |
| `ObservedRecently[cell]` | Squad viewshed | skip cells |
| `ClearedMap[room]` | Cleared map | skip rooms (invalidated by sound) |
| `Night`, `Fog` | Ambient | `HoldAndListen` |
| `SquadSize` | Members | pairs need ≥ 2 |

## Decomposition

```
Search(track)
├─ CordonAndSweep  if ModeConcentration > 0.6 && area exits ≤ 3 && SquadSize ≥ 3
│   → Overwatch(top exits by ExitWeight) → Sweep(element, mode_0) in bounds → MarkCleared
├─ SpreadSearch    if ModeConcentration ≤ 0.6 && SquadSize ≥ 2
│   → SplitElements(pairs) → each pair: loop SearchPoint(mode_i): move, Observe, Listen
├─ HoldAndListen   if Night || Fog || doctrine cautious || SquadSize == 1
│   → HoldAngle(expected reappearance points) + Listen; wait for evidence
├─ ReconByFire     if ModeConcentration > 0.7 in foliage && aggressive doctrine
│   → Suppress(mode area short burst) → watch for reaction
└─ GiveUp          if TotalParticleWeight < 0.15 || TimeSinceContact > doctrine.SearchTime
    → track → Stale; episode recorded; danger map ↑; Callout("Lost him"); resume mission, arousal +0.2
```

Particle updates continue during search: each observation kills weights (negative evidence); new sounds reweight.

## Doctrine variants

| Doctrine | Variant |
|---|---|
| Military | CordonAndSweep preferred; search 180 s |
| Stalkers | SpreadSearch; 90 s |
| Bandits | ReconByFire weight 1.3; 60 s; then loot |
| Creature pack | `FollowScent` (trail) first; cast-and-surge upwind; give up when scent < threshold |

## Jobs

| Job | Max | Claimant scoring | Lease |
|---|---|---|---|
| `Overwatch(exit)` | 1 each | LOS to exit, distance | 20 s |
| `Search(mode_i)` | 2 (pair) | Distance to mode, health | 15 s |
| `Observe(area)` | 1 | Binoculars, elevation | 20 s |
| `Listen` | any | Not moving | 10 s |

## TQS queries

| Query | Key tests (weight) |
|---|---|
| `FindSearchPoint` | Particle weight visible from point 1.0, not observed recently (filter), exposure 0.6 (avoid), distance 0.4 |
| `ExpectedReappearancePoints` | Particle exits into our viewshed 1.0 |
| `FindOverwatch(exits)` | LOS to exit (filter), cover 0.7 |

## Hard rules

- Pairs never split into singles in hostile areas (doctrine military/stalker).
- Search never ignores cleared-map invalidation by new sounds.

## Invariants and replan triggers

Invariant: `EnemyLost`. Triggers: contact regained (→ Combat), new sound percept (reweight; may switch method), teammate callout, weight collapse (reinjection), timeout.

## Failure handling

Reinjection widens area with higher speed assumptions rather than false certainty. Over budget particle updates → lower rate, never drop the track silently.

## Terrain notes

Forest: listening halts more frequent, short dwell distances. Open fields: elevation for Observe. Buildings: rooms as search units (cleared map). Swamp: water breaks scent; humans watch reed edges.

## Example trace

```
t=95.0 EnemyLost; modes: U2 0.45, U1 0.35, outside-SE 0.2 ; Concentration 0.45 → SpreadSearch
t=102 Pair(A) clears U1 → weights U1 ×0.02 ; renormalize: U2 0.69, SE 0.31
t=110 Pair(A) clears U2 → collapse → reinjection around building (speed 5 m/s)
t=180 TotalWeight 0.11 → GiveUp ; episode "attacker escaped farmhouse"
```

## Tests

- Golden: concentrated hypotheses in 3-exit area → CordonAndSweep.
- Scenario: player in one of 3 rooms → rooms cleared in probability order; particles die in cleared rooms.
- Scenario: player escaped → reinjection → GiveUp within doctrine timeout; episode recorded.
- Property: no truth leak — searched order independent of true position given same evidence.

## KPIs

Search success rate; time to re-contact; give-up time; "searched wrong place" correlation with decoy use (expected).

## Hand-offs to other domains

| Situation | Next domain |
|---|---|
| Contact regained | Root → `Combat` (method by range/position) |
| Hypotheses collapse into a building | `Siege` / `ClearBuilding` |
| GiveUp | Root → `Peaceful` with raised arousal |

## See also

`../../../03-memory-beliefs/navmesh-particle-filter.md`, `siege.md`
