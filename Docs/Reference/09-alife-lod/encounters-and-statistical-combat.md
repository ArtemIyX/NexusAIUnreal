---
title: Encounters and statistical combat
status: draft
owner: AI team
last-updated: 2026-11-25
depends-on: [discrete-event-simulation.md, ../07-combat/aim-model.md, ../15-testing-quality/arenas-and-calibration.md]
related-adrs: [adr-0008-discrete-event-alife]
---

# Encounters and statistical combat

## Purpose

Resolves meetings between squads (humans, packs, populations, hazards) in the very-far tier, and fights
between them with a **calibrated statistical model** so outcomes match what near-tier simulation would produce.

## Responsibilities / Non-goals

**Responsibilities**
- Detect encounters via time-window overlap in regions.
- Detection probabilities, outcome choice (avoid, pass, trade, ambush, fight, flee, surrender).
- Lanchester-style combat rounds, morale breaks, casualties, prisoners, corpses, loot.
- Carry-over of fight state into Far/Near on promotion ("join in progress").

**Non-goals**
- Near-tier combat (full systems), predator/prey details beyond the shared model (`11-creatures`).

## Concepts

Positions are functions of time → for two squads in a region, compute **closest approach** over their windows.

```
P(detect A→B) = f(distance at closest approach, terrain/foliage of region, time of day, weather,
                  B stealth vs A vigilance, group sizes, B activity (fire at night = visible),
                  duty coverage of POI (sleeping guards))
```

Outcomes by relations, morale and goals: avoid (reroute), pass (neutral/wary), trade/talk (friendly; rumours
exchanged), **ambush** (A detects B, B not A), **fight**, **flee**, **surrender** (prisoner record).

## Data

```cpp
// Sketch
struct FSideState {
    uint32 Squad; float Firepower; float Exposure; float Morale;
    uint16 Alive, Wounded; float Ammo; bool bSurprise;
};
struct FStatCombat {
    uint32 Id; uint32 Region; FVector3f Pos;
    FSideState A, B; uint64 StartTime; uint16 Round; uint32 Seed;
};
```

## Runtime

### Round (≈ 5 s game time)

```
Firepower_s = Σ members: WeaponValue × AmmoFactor × SkillAccuracy(range) × HealthFactor
Exposure_s  = TerrainCover(position, POI type) × Posture (defending building → low)
Surprise    = first rounds × 1.5–2 for ambusher
Hits on t   = Firepower_s × Surprise_s × Exposure_t × RangeFactor(distance)

Sample casualties (seeded): hit → wound/kill by armor class vs weapon class
Ammo −= usage; Morale −= losses, + leader alive, + numbers advantage
Morale < break threshold → retreat (move away on graph) or surrender (doctrine of both sides)
```

Creatures: firepower = melee value × pack size × courage; humans' fire/explosives get intimidation bonus.

### Outputs

- **Corpse records** at location with real (or abstract→concrete on loot) inventory.
- Wounded survivors, consumed ammo/meds, morale/trauma/hardening updates.
- **Prisoner records** (surrender) → jail POI of captor faction (if doctrine takes prisoners).
- Episodes (squad + faction), danger map update, **region event "battle heard"** → rumours, player radio.

### Calibration

Coefficients are fitted from **automated near-tier arenas** (same gear, skill, terrain) for win rate,
casualties and duration. CI compares statistical vs simulated distributions; promotions must not change who
usually wins.

### Join in progress

If a fight promotes: apply current casualties/ammo/morale, place survivors in cover facing each other (TQS),
initialize mutual tracks, place corpses so far, continue at Far/Near fidelity.

## Interfaces

| Direction | Interface |
|---|---|
| In | Squad/population records, world graph region data, doctrine (surrender rules) |
| Out | Records updates, corpses, prisoners, events, rumours |

## Parameters

| Name | Default | Range | Unit |
|---|---|---|---|
| `RoundDuration` | 5 | 2–15 | s game |
| `AmbushSurprise` | 1.75 | 1–3 | factor |
| `BreakThreshold` | doctrine | 0–1 | morale |
| `MaxRounds` | 60 | 10–200 | rounds |

## Budgets

- Encounter check ≤ 10 µs per pair; combat round ≤ 20 µs.

## Failure modes & fallbacks

| Failure | Fallback |
|---|---|
| Combat stalls (no breaks) | `MaxRounds` → both disengage |
| Calibration drift | CI gate fails; coefficients refit |

## Debugging

- A-Life map: active statistical fights, round log, side states, seeds; "promote this fight" debug button.

## Tests & KPIs

- Calibration: |win rate_stat − win rate_near| ≤ 5% for reference matchups.
- Determinism: same seed → same outcome.
- KPI: fights per hour, prisoners per hour, deaths by cause.

## Modding

Weapon/armor values, terrain cover factors and doctrine break thresholds are data.

## Open questions

- Should vehicles (none planned) or fixed MG nests get special terms?

## See also

- `economy-population-events.md`, `tier-transitions.md`, `10-psychology/surrender-and-prisoners.md`
