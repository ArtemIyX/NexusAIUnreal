---
title: Grenades and explosives
status: draft
owner: AI team
last-updated: 2026-11-25
depends-on:
  - 12-environment/hazard-framework.md
  - 02-perception/attention-salience-reflexes.md
  - 06-spatial-reasoning/tqs/tqs-overview.md
  - 07-combat/hands-and-weapon-handling.md
related-adrs:
  - adr-0004-dual-utility-selection
---

# Grenades and explosives

## Purpose

Define how AI perceives, predicts and reacts to **thrown grenades and other impending explosives** (frag, flashbang, smoke, molotov in flight, UGL rounds, explosive barrels), and how AI uses them offensively. These are the highest-urgency hazards.

## Responsibilities / Non-goals

**Responsibilities**: grenade signatures, prediction of rest point and fuse, emergency responses, squad callouts, flashbang/smoke specifics, fairness rules, offensive use rules.

**Non-goals**: grenade physics (ECS/Box3D), damage model (gameplay), fire after molotov (see [fire-and-molotov.md](fire-and-molotov.md)).

## Concepts

### Signatures

| Signature | Perceived by | Notes |
|---|---|---|
| Throw motion | Vision of thrower | Early warning for attentive agents |
| Pin pull / spoon | Hearing, very close | Quiet |
| Enemy callout ("Frag out!") | Hearing, if language understood | Doctrine |
| Flight | Vision; small object, needs fovea or motion bonus | Molotov burning rag = bright light |
| Bounce / landing | Hearing, surface-dependent clink/thud | Most common detection |
| Rolling | Hearing + vision | |
| Teammate callout ("Grenade!") | Hearing | Wedge from speaker, lower confidence |

### Prediction

- **Rest position**: ballistic + simple bounce/roll estimate along surface normal, with uncertainty σ.
- **Time to detonation**: typical fuse − time since throw (if seen) or since bounce; **skill error** applies; cooked grenades beat estimates (skill reward for the thrower).
- **Danger zone**: lethal + harm radius, minus cover counters (hard cover between grenade and agent blocks fragments).

## Data

```cpp
// Sketch — HazardDef values for a frag
FHazardDef Frag;
Frag.Type = "FragGrenade"; Frag.Class = EHazardClass::Impending; Frag.Urgency = EUrgency::Critical;
Frag.Footprint = { EShape::Sphere, /*Lethal*/ 5.f, /*Harm*/ 15.f };
Frag.Time = { /*Fuse*/ 4.0f, /*FuseJitter*/ 0.3f };
Frag.Counters = { ECounter::HardCover, ECounter::Distance, ECounter::Prone };
Frag.Signatures = { Visual(Small, MotionBonus), Audio("Bounce", 60.f), Audio("PinPull", 35.f) };
Frag.Responses = { EscapeHazard, DiveProne, ThrowBack, KickAway, CoverTeammate };
```

## Runtime

### Reaction flow

```
signature perceived ──(reaction delay ~200–400 ms)──► hazard track SUSPECTED
   ──classified──► KNOWN (type, predicted rest point, TimeToEffect)
   ──TimeToEffect < Imminent──► Emergency bucket wins (dual utility rank)
   ──► option chosen ──► verb executes ──► callout "Grenade!" (sound event)
```

### Emergency options

| Option | When | Notes |
|---|---|---|
| EscapeGrenade | Default | TQS `HazardEscape` |
| DiveProne | `TimeToEffect/TimeToEscape < 1` | Root-motion dive |
| ThrowBack | Rare: skill, bravery, within reach, estimated time > threshold | Cooked grenades punish it |
| KickAway | Close, skill, rolling surface | Optional |
| CoverTeammate | Extremely rare: loyalty, bravery, no squad escape | Sacrifice story moment |
| ShieldBehindObject | Fallback | |

### HazardEscape query

```
Generators: local ring (3–12 m), cover points within 10 m, room exits (portals) if indoors
Filters:    reachable before TimeToEffect (nav distance / sprint speed), outside lethal radius OR hard cover vs blast
Scores:     cover protection vs blast ×1.0, distance from rest point ×0.6, distance from me ×0.8 (closer better),
            not toward known enemy ×0.5, light reservation (no shared spot)
Priority:   emergency queue, no rays except optional 1 cover confirm
```

Budget fallback: move directly away from predicted rest point + prone at end.

### Squad behaviour

- First perceiver shouts "Grenade!" — teammates who hear get a hazard track (wedge + position estimate).
- Escape points use **light reservations** so two agents do not dive behind the same small rock.
- Squad HTN pauses plan; resumes after detonation.

### Flashbang and smoke

| Type | AI behaviour |
|---|---|
| Flashbang | If perceived before burst, skilled agents turn away (look intent) → reduced blind effect. Unaware → full effect (blind/deaf status, morale hit) |
| Smoke | Not dangerous. Smoke volume adds opacity to vision transmittance. Experienced agents raise arousal (assault likely), pre-aim smoke edges |

### Offensive use (AI throwing)

- Utility option `ThrowGrenade(track)`: needs grenade, safe arc (TQS `GrenadeArc` + physics sweep), no friendlies in harm radius of hypothesis, hands available.
- Callout "Frag out!" per doctrine (audible to enemies → fair).
- Hands rule: `EnsureHands(Frag)` → throw → `EnsureHands(Primary)`; `Exit` restores hands.
- Cooking: skilled agents cook when target is close and in cover.

## Interfaces

- Facts: `ImminentHazard`, `TimeToEffect`, `TimeToEscape`, `EscapeAvailable`.
- Events: `HazardImminent` (HFSM interrupt).
- TQS: `HazardEscape`, `GrenadeArc`.
- Verbs: `EscapeHazard`, `DiveProne`, `ThrowBack`, `ThrowItem`.

## Parameters

| Parameter | Unit | Default | Range |
|---|---|---|---|
| Recognition delay (frag) | ms | 300 | 150–600 |
| Fuse estimate σ (rookie / veteran) | s | 1.0 / 0.3 | 0.1–1.5 |
| ThrowBack min estimated time | s | 2.0 | 1.5–3 |
| ThrowBack base chance (eligible) | % | 5 | 0–20 |
| CoverTeammate chance (eligible) | % | 0.5 | 0–2 |
| Escape ring radius | m | 3–12 | — |

## Budgets

- HazardEscape: return within 1–2 ticks, ≤ 30 µs AI thread + ≤ 0.1 ms worker.
- Grenade events are rare; no steady-state cost.

## Failure modes & fallbacks

| Failure | Fallback |
|---|---|
| Query too slow | Move away + prone |
| Wrong classification (smoke as frag) | Escape anyway (safe failure) |
| Grenade under agent (0 distance) | Dive prone immediately |

## Debugging

- Overlay: true vs predicted rest point, lethal/harm rings, escape candidates with scores, TimeToEffect countdown on agent.
- Trace: perception time, classification, chosen option and its utility breakdown.

## Tests & KPIs

- Perceived frag at 3 m, normal fuse → escape or prone ≥ X % of seeds; reaction delay always respected.
- Unperceived frag (behind, quiet surface, no callout) → no reaction before explosion.
- Cooked frag with 1 s left → ThrowBack never chosen.
- "Grenade!" callout gives teammates a track within speech + reaction delay.
- KPIs: outcomes (escaped / prone / thrown back / killed) per skill and perception.

## Modding

New explosive = `HazardDef` with Impending class. Throw behaviour reuses `ThrowItem` verb; mods set responses.

## Open questions

- Should AI ever cook UGL rounds or use airburst? (No UGL airburst in scope.)

## See also

- [hazard-framework.md](hazard-framework.md)
- [fire-and-molotov.md](fire-and-molotov.md)
- [../07-combat/hands-and-weapon-handling.md](../07-combat/hands-and-weapon-handling.md)
