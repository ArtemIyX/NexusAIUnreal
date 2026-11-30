---
title: Substances and gear confidence
status: draft
owner: AI team
last-updated: 2026-11-25
depends-on: [morale-model.md, ../07-combat/hands-and-weapon-handling.md, ../07-combat/aim-model.md]
related-adrs: []
---

# Substances and gear confidence

## Purpose

Model how alcohol, drugs, psi protection and equipment change NPC psychology and performance, and when NPCs choose to use substances. Item definitions are shared with the player; only NPC decisions are AI scope.

## Responsibilities / Non-goals

**Responsibilities**: substance effect application to the `Psyche` component; gear confidence computation; utility options for consumption.
**Non-goals**: player screen/input effects (player systems); item economy.

## Concepts

| Factor | Effects |
|---|---|
| **Alcohol** | Fear ↓, stress ↓, aim floor ↑, reaction slower, perception ↓; courage → recklessness |
| **Stimulants** | Aggression ↑, pain ignored, stamina ↑, berserk chance ↑; crash later (fatigue, morale dip) |
| **Painkillers** | Pain masked (no morale loss from wounds) while health still drops → fight on, then collapse |
| **Psi blockers / psi protection gear** | Psi fear, phantom susceptibility and control resistance ↑ |
| **Gear confidence** | Own armour/weapon vs enemy's (recognised at vision Recognized stage) → morale modifier |

**Shared `Psyche` ECS component**: NPCs and the player read the same substance effect values; the AI owns NPC decisions, player systems own player feel.

## Data

```cpp
// Sketch
struct FSubstanceDef {                 // asset, shared with player items
    FName Id;
    TArray<FPsycheModifier> Modifiers; // {Field: Fear/Stress/Pain/Aggression, Op, Value}
    TArray<FPerfModifier>   Perf;      // {AimFloorMul, ReactionMul, PerceptionMul, StaminaMul}
    float OnsetSec, DurationSec;
    FSubstanceCrash Crash;             // effects after duration
    float BerserkWeightMul;
};

struct FActiveSubstance { FName Id; float Intensity; uint32 StartTick; };

float GearConfidence(const FGearSummary& Mine, const FGearSummary& EnemyBelieved);
// = clamp(0.5 + a·(MyArmorClass − EnemyWeaponPen) + b·(MyWeaponClass − EnemyArmorClass), 0, 1)
```

## Runtime

- Active substances stack with caps; effects follow onset → plateau → decay → crash curves.
- Morale model adds `SubstanceModifiers`; aim and perception read `PerfModifiers`.
- **Use decisions (utility)**:
  - `Drink` in daily life (stress relief, culture: bandits at night), personality drinker trait.
  - `UseStim` before assault (doctrine) or when wounded and threatened.
  - `UsePainkiller` when pain high and combat continues.
  - `UsePsiBlocker` on entering known psi zones or on psi signatures.
- Gear confidence recomputed when the primary threat track's recognised gear changes.

## Interfaces

Reads: inventory, beliefs (enemy gear), doctrine. Writes: Psyche modifiers, utility facts (`Drunk`, `Stimmed`, `GearConfidence`).

## Parameters

| Parameter | Unit | Default | Range |
|---|---|---|---|
| Alcohol aim floor mul (full) | × | 1.6 | 1–3 |
| Alcohol fear mul | × | 0.6 | 0.3–1 |
| Stim berserk weight mul | × | 2.5 | 1–5 |
| Painkiller duration | s | 300 | 60–900 |
| Gear confidence weight on morale | — | 0.15 | 0–0.3 |

## Budgets

Per agent ≤ 1 µs per tick (curves on lazy timestamps).

## Failure modes & fallbacks

- Unknown substance id in mod → ignored with cook warning.
- Enemy gear unknown → confidence 0.5 (neutral).

## Debugging

Active substance list with curves; gear confidence breakdown.

## Tests & KPIs

- Drunk guard detects player later than sober (metamorphic).
- Painkiller: wounded NPC morale unaffected by pain while active.
- KPIs: substance usage by faction/time of day.

## Modding

New substances as data (shared with player items); custom effect scripts sandboxed at low rate.

## Open questions

- Addiction/withdrawal as long-term state?

## See also

[morale-model.md](morale-model.md), [long-term-psychology.md](long-term-psychology.md)
