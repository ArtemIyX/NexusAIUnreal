---
title: "Walkthrough: distant battle to arrival (very far → far → near)"
status: draft
owner: AI team
last-updated: 2026-11-25
depends-on:
  - ../09-alife-lod/lod-tiers-and-relevance.md
  - ../09-alife-lod/discrete-event-simulation.md
  - ../09-alife-lod/encounters-and-statistical-combat.md
  - ../09-alife-lod/far-tier.md
  - ../09-alife-lod/tier-transitions.md
  - ../09-alife-lod/records-and-persistence.md
  - ../02-perception/hearing-propagation.md
---

# Walkthrough: distant battle to arrival

A firefight starts far from the player as a **statistical** A-Life encounter, becomes audible as a **far-tier** fight, and is **promoted to near** while still in progress when the player arrives. Nothing pops, teleports or restarts.

---

## 1. Scenario setup

- **Squads:**
  - "Duty-12" (4, military doctrine, average gear) travelling north on a road.
  - "Bandits-5" (5, bandit doctrine, mixed gear) camped in a ruined farm along that road.
- **Player:** 1.8 km south, walking north.
- **Tier radii (example, [lod-tiers-and-relevance](../09-alife-lod/lod-tiers-and-relevance.md)):** near ≤ 200 m (demote at 280 m), far ≤ 900 m (demote 1100 m), very far beyond.
- Time of day: 14:00, clear.

---

## 2. Phase 1 — Very far: encounter and statistical combat (t = 0)

### Discrete events ([discrete-event-simulation](../09-alife-lod/discrete-event-simulation.md))
- Duty-12 `ArriveNode` (farm crossroads) at 14:00:00 → region has Bandits-5 → `EncounterCheck`.

### Encounter ([encounters-and-statistical-combat](../09-alife-lod/encounters-and-statistical-combat.md))
```
P(detect Duty→Bandits) = f(distance 80 m, ruins cover, daytime, bandit vigilance (drinking!), sizes) = 0.62
P(detect Bandits→Duty) = 0.71 (road open, lookout slot occupied)
Roll (seeded) → Bandits detect first → ambush advantage
Relations: hostile → Fight
```

### Combat rounds (5 s simulated each)
```
Firepower_B = Σ weapon × ammo × skill(80 m) × health = 3.1
Exposure_D  = 0.8 (road)     Exposure_B = 0.4 (ruins)
Surprise_B  = 1.7 (first 2 rounds)
H_D = 3.1 × 1.7 × 0.8 × RangeFactor = 4.2 expected hits → sampled: 1 KIA, 1 WIA
...
```
- After 3 rounds (15 s simulated): Duty 1 KIA, 1 WIA; Bandits 1 WIA. Morale Duty 0.52, Bandits 0.71.
- Corpse record created for the KIA (real inventory, [records-and-persistence](../09-alife-lod/records-and-persistence.md)).
- **Region event** "battle heard" published (radius ~1.5 km).

---

## 3. Phase 2 — Player hears it; promotion to far (t ≈ 18 s)

### Relevance
- Player 1.8 km away; region event audible. Relevance manager: the battle emits sound the player can hear → **promote both squads to far** (sound emission needs far-tier fidelity).

### Very far → far ([tier-transitions](../09-alife-lod/tier-transitions.md))
```
1. Catch up: positions from graph + combat state at now
2. Materialize light ECS entities (no animation): positions in cover around the farm
   (TQS MaterializePoint: near graph pos, in cover facing each other, not visible to player)
3. Initialize far brains: squad HTN (low rate), Gaussian tracks of each other (mutual knowledge)
4. Carry over: casualties, ammo, morale, corpse
```

### Far-tier fight ([far-tier](../09-alife-lod/far-tier.md))
- Sampled shots from the same error distributions, simplified ballistic rays via Box3D at low rate.
- **Real sound events** (`Gunshot`, Count coalesced) and **tracers** emitted.
- Player at 1.8 km hears distant thumps (low-frequency, absorption high → "thumpy") ([hearing-propagation](../02-perception/hearing-propagation.md)).

---

## 4. Phase 3 — Approach (t ≈ 18 s → 4 min)

- Player hurries north. Fight continues in far tier: Duty's morale 0.5, doctrine → `FixAndFlank` at low rate (far brain, [fix-and-flank](../04-decision/htn/domains/fix-and-flank.md)).
- At t ≈ 2:30, Duty's flanker reaches the farm's west wall; a bandit is killed (sampled). Bandit morale 0.48.
- The player's perception of the battle: real far-tier sound events → the player can triangulate with their ears.

---

## 5. Phase 4 — Promotion to near mid-fight (t ≈ 4:05, player at 230 m)

### Relevance
- Player within 200 m of Bandits-5 and the area is in the player's view cone with binoculars → near promotion for **both squads** (squad is the LOD unit), one squad per frame ([scheduler-and-budgets](../01-core-runtime/scheduler-and-budgets.md)).

### Far → near ([tier-transitions](../09-alife-lod/tier-transitions.md))
```
Frame N:   promote Duty-12
  - body: full ECS components (animation, full capsule, weapons) — add/remove components (`ecs-contract`)
  - inventory: concrete (generated once from seed at first materialization, stored)
  - mind: HFSM enters state mapped from intent (Flanker: TacticalMove; others: SupportByFire)
  - beliefs: tracks re-inflated → particles seeded from far Gaussians
  - VisPairs seeded from squad-level visibility (no "re-detect from zero")
Frame N+1: promote Bandits-5 (same)
Presentation: no fade needed — positions already off-screen or matched to far positions
```
- **Corpses** (Duty KIA, Bandit KIA) are already on the ground with their gear.
- Animations start mid-loop; motion matching picks up current velocities.

### Near fight continues
- Duty's flanker now clears the farm's west ruin (`ClearBuilding` small variant, [clear-building](../04-decision/htn/domains/clear-building.md)).
- Bandits' morale: Wavering → one bandit **surrenders** to Duty (doctrine allows prisoners, [surrender-and-prisoners](../10-psychology/surrender-and-prisoners.md)).

---

## 6. Cross-section trace (frame N, t = 4:05.016)

```
[LOD]    Promote squad Duty-12 (relevance 0.91: dist 230 m, in player view (binoculars), engaged)
         members 3 alive (1 WIA), placement: kept far positions (validated on navmesh), visible-to-player: 0
[REC]    inventory concrete: already (first materialized at far tier) ✓
[HFSM]   Flanker → Root/Combat/SquadJob/TacticalMove (intent FixAndFlank.maneuver)
[BELIEF] track(Bandits-5 member 2): far Gaussian σ 4 m → 24 particles seeded
[VIS]    VisPairs seeded from squad visibility: 2 pairs Stage=Identified
[COMBAT] carried: Duty ammo 61 %, morale 0.49; Bandits ammo 44 %, morale 0.41
[BUDGET] promotions this frame: 1 squad (cap 1) — Bandits-5 next frame
```

---

## 7. Branches

| Branch | Trigger | Outcome |
|---|---|---|
| A: player arrives too late | Fight ends at far tier | Survivors loot (activity with time), corpses stay, scavengers attracted later |
| B: player watches from 500 m with a scope | Presentation LOD needs render | Squads promoted earlier along view direction (optics extend radius) |
| C: overload (many promotions) | Budget cap | Promotions spread over frames; least relevant squads wait |
| D: player turns away | Demote with hysteresis | Back to far at 280 m, then very far at 1.1 km; combat state carried statistically |
| E: placement would be visible | `MaterializePoint` finds no hidden point | Promotion delayed or point chosen further back along route |

---

## 8. What this demonstrates

- **One record, three executors:** intent and state carried across tiers.
- **Position as a function of time:** no teleporting.
- **Combat continuity:** casualties, ammo, morale, corpses, mutual knowledge survive promotion.
- **Sound before sight:** the player hears the far-tier battle before seeing it.
- **Calibration** keeps outcomes consistent across tiers.

---

## 9. Related tests

- Calibration arena: same matchup statistical vs near-tier → win rate within ±5 %, casualties within band ([arenas-and-calibration](../15-testing-quality/arenas-and-calibration.md)).
- Invariant: inventory of an agent is identical before and after any promotion/demotion cycle.
- Invariant: no materialization inside any player's visible area (VisPair-style check).
- Scenario: promote mid-fight → no agent re-enters `Unaware` against an enemy it had a track of.
- Perf: mass promotion respects per-frame cap; p99 tick within budget.
