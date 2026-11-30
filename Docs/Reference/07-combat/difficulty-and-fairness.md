---
title: Difficulty and fairness
status: draft
owner: AI team
last-updated: 2026-11-25
depends-on:
  - aim-model.md
  - ../05-squads-factions/attack-tokens-and-targeting.md
  - ../15-testing-quality/arenas-and-calibration.md
related-adrs: []
---

# Difficulty and fairness

## Purpose

Define how difficulty is expressed (skill and tactics, never hidden stat bonuses) and the
non-negotiable fairness rules that keep a brutal Tarkov/GAMMA-style AI feeling **earned**.

## Responsibilities / Non-goals

| Responsibilities | Non-goals |
|---|---|
| Archetype skill presets | Player-side difficulty options (damage taken etc.) |
| Fairness invariants (hard constraints) | |
| Target hit curves and calibration process | |
| Difficulty preset → parameter mapping | |

## Concepts

### Difficulty = skill parameters + tactics

| Lever | Examples |
|---|---|
| Aim skill | Reaction, AcquireTau, error floor, lead, recoil control, range estimation |
| Perception skill | Localization accuracy, recognition speed |
| Tactics | Doctrine weights, attack token capacities, learning caps |
| Morale | Bravery/discipline ranges |

**Never:** more health, more damage, wallhacks, hidden accuracy boosts.

### Fairness rules (non-negotiable, enforced as constraints/tests)

1. No hit on a body point that wasn't visible (VisPair) to the shooter recently.
2. Perception delay + acquisition time before any aimed shot. Only pre-held angles skip
   acquisition — and holding is visible (posture, laser, weapon direction).
3. Misses are physical; convergence produces warning tracers/near misses before hits.
4. Attack tokens cap simultaneous attackers.
5. Stress/suppression degrade AI aim as the player expects.
6. No decisions from truth (omniscience detector in dev/playtest).
7. Neutral/wary groups never fire without warning unless attacked or turned hostile.

## Data

```cpp
// Sketch
struct FDifficultyPreset {
    FName Id;                          // Normal, Hard, Hardcore
    float AimSkillScale;               // interpolates archetype params toward rookie/elite
    float TokenCapacityScale;
    float LearningCapScale;            // adaptation caps
    float GrabEscapeScale;             // creatures: harsh but telegraphed
};
```

## Runtime

- Archetypes provide base parameters; difficulty preset rescales within declared ranges.
- Fairness rules are checked as constraints in engagement/aim code and as invariants in tests.

### Starting archetype table

| Archetype | Reaction | AcquireTau | Floor | Lead | Recoil ctrl | Head pref |
|---|---|---|---|---|---|---|
| Rookie bandit | 300–450 ms | 0.8 s | 2.5° | 0.4 | 0.3 | 0.05 |
| Average stalker | 220–320 ms | 0.5 s | 1.5° | 0.6 | 0.5 | 0.15 |
| Veteran military | 180–250 ms | 0.35 s | 0.8° | 0.8 | 0.75 | 0.3 |
| Elite / sniper | 150–220 ms | 0.25 s | 0.4° | 0.9 | 0.85 | 0.5 |

### Tuning by target curves

Designers define **target hit-probability curves**: distance × target state (static/moving,
exposed/partial) × shooter state. Bot arenas measure real curves; a tuning tool fits
`AcquireTau`, `ErrorFloor`, `TrackingPenalty`… Each curve is a CI regression test. Also measure
time-to-first-hit and TTK against the player bot.

## Interfaces

| Direction | Data |
|---|---|
| In | Archetype assets, difficulty preset |
| Out | Effective skill parameters, token capacities, caps |

## Parameters

| Parameter | Default | Range |
|---|---|---|
| Hit curve tolerance (CI) | ±5% abs | 2–10% |
| Visibility age for hits | 150 ms | fixed rule |

## Budgets

No runtime cost beyond parameter lookup.

## Failure modes & fallbacks

| Failure | Fallback |
|---|---|
| Preset pushes param outside range | Clamped; cook warning |
| Hit curve regression | CI fails; requires baseline update with reason |

## Debugging

Fairness audit view per hit on player: visible point, VisPair age, acquisition, error breakdown.
"Every hit must be explainable."

## Tests & KPIs

- Invariants above as property tests.
- Hit curves, TTK, time-to-first-hit per archetype × difficulty.
- Player win-rate band over playthrough (with learning enabled).

## Modding

Archetypes and presets are data; fairness rules are not overridable by mods.

## Open questions

- Accessibility: optional HUD hints for AI states? (Default: no meters.)

## See also

- [Aim model](aim-model.md) · [Attack tokens](../05-squads-factions/attack-tokens-and-targeting.md)
