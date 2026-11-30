---
title: Personality and archetypes
status: draft
owner: AI team
last-updated: 2026-11-25
depends-on: [utility-ai.md, ../../07-combat/aim-model.md]
related-adrs: [adr-0004]
---

# Personality and archetypes

## Purpose

Defines how individuals differ: **personality axes** (style), **skill parameters** (competence) and **archetypes** (presets). Designers tune a few high-level axes instead of hundreds of low-level numbers, which keeps the tuning space small and robust.

## Responsibilities / Non-goals

- **Responsible for:** axis definitions, mapping axes → weight multipliers / curve shifts / inertia / morale traits, archetype presets, per-individual rolls.
- **Not responsible for:** learning (see `16-learning`), long-term trait drift mechanics (hardening is in the morale doc; it only edits values defined here).

## Concepts

### Three separate layers

| Layer | Examples | Affects |
|---|---|---|
| **Personality axes** (style) | Aggression, Caution, Discipline, Teamwork, Greed, Curiosity | Utility weights, curve shifts, inertia, HTN doctrine bias |
| **Psychological traits** (morale) | Bravery, Fanaticism, Temperament, Loyalty, Deceit, Cruelty | Morale model, breakdown outcomes, compliance |
| **Skill** (competence) | ReactionMs, AcquireTau, ErrorFloor, LeadAccuracy, RangeEstError, RecoilControl, Hearing/Vision skill, LocalizationSkill | Aim, perception, classification |

**Rule:** personality changes *what* an agent prefers; skill changes *how well* it executes. Learning never changes skill.

### Axis mapping

Each axis is a value in [0,1] and maps through **mapping tables**:

```
Aggression  → Push ×(0.7..1.4), TakeCover ×(1.2..0.85), Engage ×(0.9..1.2), stalemate timer ×(1.3..0.7)
Caution     → Exposure curve midpoint shift (−0.15..+0.15), Observe weight, smoke usage
Discipline  → InertiaBonus (0.05..0.3), morale contagion resistance, trigger discipline
Teamwork    → DoJob weight, callout frequency, rescue willingness
Greed       → Loot weight, robbery outcomes, trade prices
Curiosity   → Investigate weight, novelty bonus in daily life
```

Mappings are curves (asset `UAIPersonalityMapping`) so designers can shape them.

## Data

```cpp
// Sketch
struct FPersonality {               // per individual, rolled once (seeded)
    float Aggression, Caution, Discipline, Teamwork, Greed, Curiosity;
};
struct FPsychTraits { float Bravery, Fanaticism, Temperament, Loyalty, Deceit, Cruelty; };
struct FSkillProfile {
    float ReactionMs, AcquireTau, ErrorFloorDeg, TrackingPenalty, LeadAccuracy,
          RangeEstError, RecoilControl, FlinchResist, HeadPreference,
          HearingSkill, VisionSkill, LocalizationSkill, ClassificationSkill;
};
struct FArchetypeDef {              // asset
    FName Id;                       // "Bandit.Rookie", "Military.Veteran", "Stalker.Average", "Dog.Pack"
    FRangeSet PersonalityRanges;    // min/max per axis
    FRangeSet TraitRanges;
    FSkillProfile Skill;            // with per-field jitter ranges
    TArray<FTraitTag> Tags;         // Smoker, Musician, Drinker, Loner, Gambler, Storyteller...
    TSoftObjectPtr<UAIUtilityProfile> Profile;
};
```

### Archetype starting values (skill)

| Archetype | Reaction | AcquireTau | Floor | Lead | Recoil ctrl | Head pref |
|---|---|---|---|---|---|---|
| Rookie bandit | 300–450 ms | 0.8 s | 2.5° | 0.4 | 0.3 | 0.05 |
| Average stalker | 220–320 ms | 0.5 s | 1.5° | 0.6 | 0.5 | 0.15 |
| Veteran military | 180–250 ms | 0.35 s | 0.8° | 0.8 | 0.75 | 0.3 |
| Elite / sniper | 150–220 ms | 0.25 s | 0.4° | 0.9 | 0.85 | 0.5 |

Tuned later against target hit curves (`15-testing-quality/arenas-and-calibration.md`).

### Faction culture

A faction applies **doctrine deltas** on top of archetypes (e.g. military: Discipline +0.2, bandits: Aggression +0.1, Discipline −0.2). See `../htn/doctrine.md`.

## Runtime

- At spawn/materialization: roll personality and traits uniformly within archetype ranges using the agent seed (deterministic, stable across LOD promotions).
- Cook-time: mapping tables baked into per-option multiplier LUTs; runtime cost is one multiply per option.
- Trait drift (hardening, trauma) edits values within bounds, persisted in the agent record.

## Interfaces

| Consumer | Reads |
|---|---|
| Utility | `PersonalityMul(option)`, curve shifts, inertia |
| Morale | Psych traits |
| Aim / perception | Skill profile |
| HTN | Doctrine bias (via faction) |
| Daily life | Tags (smoker, musician...) |

## Parameters

| Parameter | Default | Range |
|---|---|---|
| Axis range width per archetype | 0.3 | 0–1 |
| Max weight multiplier from personality | 1.5 | 1–2 |
| Skill jitter per individual | ±10% | 0–20% |

## Budgets

Negligible (cooked multipliers).

## Failure modes & fallbacks

- Extreme combinations producing broken behaviour → sensitivity sweeps over axis corners; ranges narrowed by validation.
- Personality multipliers cannot override bucket ranks or enter conditions (by construction).

## Debugging

Agent inspector shows rolled axes, traits, skill, and the active multiplier per option.

## Tests & KPIs

- Metamorphic: Aggression ↑ → push frequency not ↓; Caution ↑ → exposure time not ↑.
- Corner sweeps: all axes at 0/1 combinations pass invariants.
- KPI: behaviour variety within an archetype (option distribution entropy).

## Modding

Mods add archetypes, tags, mapping curves; values validated against declared ranges.

## Open questions

- Whether learning (hardening) may promote archetypes visually (gear/appearance).

## See also

`utility-ai.md`, `../../07-combat/aim-model.md`, `../../10-psychology/` (morale and psychology docs), `../htn/doctrine.md`
