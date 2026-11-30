---
title: Consideration library
status: draft
owner: AI team
last-updated: 2026-11-25
depends-on: [utility-ai.md, ../../03-memory-beliefs/derived-facts.md]
related-adrs: [adr-0004]
---

# Consideration library

## Purpose

A shared, documented set of reusable considerations (input + range + curve) used by all utility profiles, so designers compose behaviour from known building blocks instead of inventing new curves per option. A fix in the library fixes every profile that uses it.

## Responsibilities / Non-goals

- **Responsible for:** canonical inputs, normalization ranges in physical units, standard curve presets, documentation of intent.
- **Not responsible for:** producing the facts (beliefs/TQS/morale do), safety rules (enter conditions).

## Concepts

A library entry is a `UAIConsideration` asset:

| Field | Meaning |
|---|---|
| Input | A blackboard fact key or a small expression (condition VM) |
| Range | Absolute `[min, max]` in physical units |
| Curve | Preset or custom `FRuntimeFloatCurve`, baked to LUT |
| Intent | One sentence: what question it answers |
| Tags | Domain (combat, needs, creature, social...) |

### Curve presets

| Preset | Shape | Typical use |
|---|---|---|
| `Linear` | y = x | Proportional preferences |
| `LinearInv` | y = 1 − x | "Less is better" |
| `Urgent` | y = x³ | Matters only near the top |
| `UrgentInv` | y = 1 − x³ | Matters only near the bottom (low ammo) |
| `SoftThreshold(m, k)` | logistic around m | "Close enough to matter" |
| `Step(t)` | 0 below t, 1 above | Gate (use sparingly; prefer enter conditions) |
| `Bell(c, w)` | peak at c | Preferred band (engagement range) |
| `Floor(f)` | max(f, x) | Never fully veto |

## Data: standard entries

### Combat / survival

| Id | Input | Range | Curve | Intent |
|---|---|---|---|---|
| `C.ExposureToThreats` | `ExposureToThreats` | 0–1 | Linear | How visible am I to believed enemies |
| `C.HealthLow` | `HealthPct` | 0–1 | UrgentInv | Low health matters only when really low |
| `C.Bleeding` | `BleedRate` | 0–5 HP/s | SoftThreshold(1.5) | Is bleeding serious |
| `C.Suppression` | `Suppression` | 0–1 | Linear | Am I pinned |
| `C.MagLow` | `MagFraction` | 0–1 | UrgentInv | Need reload |
| `C.ThreatClosingInv` | `ThreatClosingSpeed` | 0–6 m/s | logistic inverted | Is it safe to do a long action |
| `C.SafetyWindow` | expr: `(1−Exposure)·(1−Closing)` | 0–1 | Linear | Can I afford reload/heal |
| `C.InWeaponRange` | `ThreatDistance` / weapon effective range | 0–2 | Bell(0.6, 0.5) | Is target in my effective band |
| `C.HitProbability` | `HitProbEstimate` | 0–1 | Linear | Worth shooting |
| `C.TargetThreat` | track `ThreatEstimate` | 0–1 | Linear | Dangerous target |
| `C.VisibleFraction` | VisPair `V` | 0–1 | Power(0.5) | Can I see it |
| `C.VulnerableWindow` | `EnemyVulnerableWindow` | 0–1 | Step(0.5) | Enemy reloading/healing |
| `C.Outnumber` | `ForceRatio` | 0–3 | SoftThreshold(1.2) | Advantage |
| `C.RoleMatch` | job role vs my role | 0–1 | Linear | Am I the right person |
| `C.JobDistance` | path distance to job | 0–100 m | LinearInv | Close enough |
| `C.CommitmentHeld` | attack token held | 0/1 | Step | May I push |

### Morale / psychology

| Id | Input | Range | Curve | Intent |
|---|---|---|---|---|
| `M.Fear` | `Fear` | 0–1 | Linear | |
| `M.MoraleLow` | `Morale` | 0–1 | UrgentInv | Will to fight gone |
| `M.Anger` | `Anger` | 0–1 | Linear | Revenge drive |
| `M.Stress` | `Stress` | 0–1 | Bell(0.4, 0.3) | Inverted-U performance |

### Needs / daily life

| Id | Input | Range | Curve |
|---|---|---|---|
| `N.Hunger` | `Hunger` | 0–1 | Urgent |
| `N.Fatigue` | `Fatigue` | 0–1 | Urgent |
| `N.Boredom` | `Boredom` | 0–1 | Linear |
| `N.Social` | `SocialNeed` | 0–1 | Linear |
| `N.Cold` | `Cold` | 0–1 | SoftThreshold(0.5) |
| `N.FriendsPresent` | friends at slot | 0–4 | Linear |
| `N.Novelty` | time since last same activity | 0–3600 s | Linear |
| `N.TimeWindow` | schedule preference | 0–1 | Linear |

### Creatures

| Id | Input | Range | Curve |
|---|---|---|---|
| `K.Courage` | `Courage − Threat` | −1–1 | SoftThreshold(0) |
| `K.Hunger` | `Hunger` | 0–1 | Urgent |
| `K.ScentStrength` | scent concentration | 0–1 | Power(0.5) |
| `K.PreyVulnerable` | prey wounded/isolated | 0–1 | Linear |
| `K.TerritoryIntrusion` | distance into territory | 0–1 | Linear |
| `K.FireNear` | fire distance | 0–15 m | LinearInv |

### Hazards

| Id | Input | Range | Curve |
|---|---|---|---|
| `H.TimeRatio` | `TimeToEffect / TimeToEscape` | 0–3 | SoftThreshold(1) |
| `H.Severity` | hazard severity | 0–1 | Linear |
| `H.Protected` | counters available | 0–1 | LinearInv |

## Runtime

Considerations are cooked into `FUtilityConsideration` (bytecode input, range, LUT). Inputs are read from SoA blackboards through cooked offsets. Expensive inputs are **always precomputed facts**.

## Interfaces

- Reads: blackboard keys listed in `03-memory-beliefs/derived-facts.md` and `reference/facts-and-blackboard-keys.md` (generated).
- Used by: utility profiles, HTN method scoring, job bidding, TQS scoring curves (shared LUT code).

## Parameters

LUT size 64 samples; input clamp always applied.

## Budgets

One consideration ≈ 1 bytecode read + 1 LUT sample (~20–40 ns).

## Failure modes & fallbacks

| Risk | Rule |
|---|---|
| Double counting (Exposure and InCover) | Cook validator warns when correlated inputs appear in one option |
| Booleans as considerations | Warning; move to enter condition |
| Relative ranges | Forbidden; absolute only |

## Debugging

The library browser shows every profile using an entry, and live input distributions from telemetry (helps pick ranges).

## Tests & KPIs

- Unit: LUT sampling matches curve within 1%.
- KPI: per-entry "dominant minimum" frequency across profiles.

## Modding

Mods add library entries and curve presets. Inputs from mod scripts must be declared as facts with ranges.

## Open questions

- Whether to auto-suggest ranges from telemetry percentiles.

## See also

`utility-ai.md`, `weight-fitting.md`, `../../03-memory-beliefs/derived-facts.md`
